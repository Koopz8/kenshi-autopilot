'use strict';
// Twitch chat over IRC (TLS). Read-only with no token; set botUsername +
// oauthToken (chat:read chat:edit) to reply in chat.
const tls = require('tls');

class Twitch {
  constructor(cfg, onMessage, log) {
    this.cfg = cfg; this.onMessage = onMessage; this.log = log;
    this.platform = 'twitch';
    this.sock = null; this.buf = ''; this.ready = false; this.queue = []; this.backoff = 2000;
    this.canSend = !!(cfg.botUsername && cfg.oauthToken);
  }
  start() {
    if (!this.cfg.channel) return;
    this.connect();
    setInterval(() => this.flush(), 1600);
  }
  connect() {
    const chan = this.cfg.channel.toLowerCase().replace(/^#/, '');
    const s = tls.connect(6697, 'irc.chat.twitch.tv', { servername: 'irc.chat.twitch.tv' }, () => {
      const nick = this.canSend ? this.cfg.botUsername.toLowerCase() : 'justinfan' + Math.floor(10000 + Math.random() * 80000);
      const pass = this.canSend ? (this.cfg.oauthToken.startsWith('oauth:') ? this.cfg.oauthToken : 'oauth:' + this.cfg.oauthToken) : 'SCHMOOPIIE';
      s.write(`CAP REQ :twitch.tv/tags\r\nPASS ${pass}\r\nNICK ${nick}\r\nJOIN #${chan}\r\n`);
    });
    this.sock = s;
    s.setEncoding('utf8');
    s.on('data', d => {
      this.buf += d;
      let i;
      while ((i = this.buf.indexOf('\r\n')) >= 0) { const line = this.buf.slice(0, i); this.buf = this.buf.slice(i + 2); this.line(line); }
    });
    const retry = () => {
      if (this.sock !== s) return;
      this.ready = false; this.sock = null;
      this.log(`twitch: disconnected, retrying in ${this.backoff / 1000}s`);
      setTimeout(() => this.connect(), this.backoff);
      this.backoff = Math.min(60000, this.backoff * 2);
    };
    s.on('error', e => { this.log('twitch: ' + e.message); });
    s.on('close', retry);
  }
  line(line) {
    if (line.startsWith('PING')) { this.sock.write('PONG' + line.slice(4) + '\r\n'); return; }
    if (/ 366 /.test(line)) { this.ready = true; this.backoff = 2000; this.log(`twitch: joined #${this.cfg.channel}${this.canSend ? '' : ' (read-only)'}`); return; }
    if (/NOTICE \* :Login authentication failed/.test(line)) { this.log('twitch: login failed, check oauthToken'); return; }
    const m = /^(?:@(\S+) )?:([^!]+)![^ ]+ PRIVMSG #\S+ :(.*)$/.exec(line);
    if (!m) return;
    const tags = {};
    (m[1] || '').split(';').forEach(kv => { const j = kv.indexOf('='); if (j > 0) tags[kv.slice(0, j)] = kv.slice(j + 1); });
    const name = tags['display-name'] || m[2];
    const badges = tags.badges || '';
    this.onMessage({ platform: 'twitch', name, text: m[3], mod: /broadcaster|moderator/.test(badges) });
  }
  say(text) { if (this.canSend) this.queue.push(text.slice(0, 480)); if (this.queue.length > 20) this.queue.splice(0, this.queue.length - 20); }
  flush() {
    if (!this.ready || !this.queue.length || !this.sock) return;
    const chan = this.cfg.channel.toLowerCase().replace(/^#/, '');
    this.sock.write(`PRIVMSG #${chan} :${this.queue.shift()}\r\n`);
  }
  status() { return { platform: 'twitch', on: !!this.cfg.channel, connected: this.ready, canSend: this.canSend }; }
}
module.exports = Twitch;

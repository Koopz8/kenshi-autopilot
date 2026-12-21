'use strict';
// Kick chat. Reading uses Kick's public realtime websocket (no login needed; it
// moved from Pusher to Centrifugo in late 2026: an anonymous token from
// web.kick.com, then subscribe to chatrooms.<id>.v2), and
// needs the channel's chatroom id: set kick.chatroomId, or set kick.channel and
// we try https://kick.com/api/v2/channels/<channel> (often blocked by
// Cloudflare, so the id in config is the reliable way; it is the number after
// "chatroom":{"id": on that page in a browser).
// Replying needs an app token from https://kick.com/settings/developer with the
// chat:write scope: set kick.accessToken and kick.broadcasterUserId.
const API = 'https://web.kick.com/api/v1/realtime';
const HDRS = { 'User-Agent': 'Mozilla/5.0', 'Content-Type': 'application/json', Accept: 'application/json' };

class Kick {
  constructor(cfg, onMessage, log) {
    this.cfg = cfg || {}; this.onMessage = onMessage; this.log = log;
    this.platform = 'kick';
    this.ws = null; this.connected = false; this.queue = []; this.backoff = 2000;
    this.canSend = !!(this.cfg.accessToken && this.cfg.broadcasterUserId);
  }
  async start() {
    if (!this.cfg.chatroomId && !this.cfg.channel) return;
    if (typeof WebSocket === 'undefined') { this.log('kick: needs Node 22+ (built-in WebSocket)'); return; }
    if (!this.cfg.chatroomId) {
      try {
        const r = await fetch(`https://kick.com/api/v2/channels/${encodeURIComponent(this.cfg.channel)}`, { headers: { 'User-Agent': 'Mozilla/5.0', Accept: 'application/json' } });
        const j = await r.json();
        this.cfg.chatroomId = j && j.chatroom && j.chatroom.id;
        if (!this.cfg.broadcasterUserId && j && j.user_id) this.cfg.broadcasterUserId = j.user_id;
      } catch (e) { /* blocked */ }
      if (!this.cfg.chatroomId) { this.log('kick: could not look up the chatroom id; put kick.chatroomId in config.json'); return; }
    }
    this.connect();
    setInterval(() => this.flush(), 1500);
  }
  async connect() {
    let url, token;
    try {
      const client = { id: 'kb-' + Math.random().toString(36).slice(2), type: 'web' };
      const c = await (await fetch(`${API}/channels/${this.cfg.chatroomId}/chat/connection`, { method: 'POST', headers: HDRS,
        body: JSON.stringify({ client, capabilities: { accepted_providers: [{ provider: 'centrifugo' }] } }) })).json();
      const conn = ((c.data || {}).connections || []).find(x => x.provider === 'centrifugo');
      url = conn && conn.credentials && conn.credentials.url;
      const a = await (await fetch(`${API}/auth/connection`, { method: 'POST', headers: HDRS, body: JSON.stringify({ client_id: client.id }) })).json();
      token = a && a.data && a.data.token;
    } catch (e) { this.log('kick: lookup failed ' + e.message); }
    if (!url || !token) { this.retryLater(); return; }
    const ws = new WebSocket(url);
    this.ws = ws;
    ws.onopen = () => ws.send(JSON.stringify({ id: 1, connect: { token, name: 'js' } }));
    ws.onmessage = e => {
      for (const line of String(e.data).split('\n')) {
        if (!line) continue;
        let m; try { m = JSON.parse(line); } catch (x) { continue; }
        if (!Object.keys(m).length) { ws.send('{}'); continue; }          // ping
        if (m.id === 1 && m.connect) {
          ws.send(JSON.stringify({ id: 2, subscribe: { channel: `chatrooms.${this.cfg.chatroomId}.v2` } }));
          // The token expires: reconnect with a fresh one a minute early.
          if (m.connect.expires && m.connect.ttl) setTimeout(() => { if (this.ws === ws) ws.close(); }, Math.max(60, m.connect.ttl - 60) * 1000);
        } else if (m.id === 2) {
          if (m.error) { this.log('kick: subscribe failed ' + JSON.stringify(m.error)); continue; }
          this.connected = true; this.backoff = 2000;
          this.log(`kick: reading chatroom ${this.cfg.chatroomId}${this.canSend ? '' : ' (read-only)'}`);
        } else if (m.push && m.push.pub && m.push.pub.data) {
          const env = m.push.pub.data;
          if (env.event !== 'App\\Events\\ChatMessageEvent') continue;
          let d; try { d = typeof env.data === 'string' ? JSON.parse(env.data) : env.data; } catch (x) { continue; }
          const sender = d.sender || {};
          const badges = ((sender.identity || {}).badges || []).map(b => b.type).join(',');
          this.onMessage({ platform: 'kick', name: sender.username || sender.slug || '?', text: String(d.content || ''),
                           mod: /broadcaster|moderator/.test(badges) });
        }
      }
    };
    ws.onclose = () => { if (this.ws !== ws) return; this.ws = null; this.retryLater(); };
    ws.onerror = () => {};
  }
  retryLater() {
    const was = this.connected;
    this.connected = false;
    // A planned token refresh reconnects at once; failures back off.
    const wait = was ? 1000 : this.backoff;
    if (!was) { this.log(`kick: disconnected, retrying in ${wait / 1000}s`); this.backoff = Math.min(60000, this.backoff * 2); }
    setTimeout(() => this.connect(), wait);
  }
  say(text) { if (this.canSend) this.queue.push(text.slice(0, 480)); if (this.queue.length > 20) this.queue.splice(0, this.queue.length - 20); }
  async flush() {
    if (!this.queue.length) return;
    const content = this.queue.shift();
    try {
      const r = await fetch('https://api.kick.com/public/v1/chat', {
        method: 'POST',
        headers: { Authorization: `Bearer ${this.cfg.accessToken}`, 'Content-Type': 'application/json' },
        body: JSON.stringify({ broadcaster_user_id: Number(this.cfg.broadcasterUserId), content, type: 'bot' }),
      });
      if (!r.ok) this.log(`kick: send failed (${r.status})`);
    } catch (e) { this.log('kick: send failed ' + e.message); }
  }
  status() { return { platform: 'kick', on: !!(this.cfg.chatroomId || this.cfg.channel), connected: this.connected, canSend: this.canSend }; }
}
module.exports = Kick;

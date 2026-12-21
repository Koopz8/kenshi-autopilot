'use strict';
// Kick chat. Reading uses Kick's public Pusher websocket (no login needed), and
// needs the channel's chatroom id: set kick.chatroomId, or set kick.channel and
// we try https://kick.com/api/v2/channels/<channel> (often blocked by
// Cloudflare, so the id in config is the reliable way; it is the number after
// "chatroom":{"id": on that page in a browser).
// Replying needs an app token from https://kick.com/settings/developer with the
// chat:write scope: set kick.accessToken and kick.broadcasterUserId.
const PUSHER = 'wss://ws-us2.pusher.com/app/32cbd69e4b950bf97679?protocol=7&client=js&version=8.4.0&flash=false';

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
  connect() {
    const ws = new WebSocket(PUSHER);
    this.ws = ws;
    ws.onmessage = e => {
      let msg; try { msg = JSON.parse(e.data); } catch (x) { return; }
      if (msg.event === 'pusher:connection_established') {
        ws.send(JSON.stringify({ event: 'pusher:subscribe', data: { auth: '', channel: `chatrooms.${this.cfg.chatroomId}.v2` } }));
      } else if (msg.event === 'pusher_internal:subscription_succeeded') {
        this.connected = true; this.backoff = 2000;
        this.log(`kick: reading chatroom ${this.cfg.chatroomId}${this.canSend ? '' : ' (read-only)'}`);
      } else if (msg.event === 'pusher:ping') {
        ws.send(JSON.stringify({ event: 'pusher:pong', data: {} }));
      } else if (msg.event === 'App\\Events\\ChatMessageEvent') {
        let d; try { d = typeof msg.data === 'string' ? JSON.parse(msg.data) : msg.data; } catch (x) { return; }
        const sender = d.sender || {};
        const badges = ((sender.identity || {}).badges || []).map(b => b.type).join(',');
        this.onMessage({ platform: 'kick', name: sender.username || sender.slug || '?', text: String(d.content || ''),
                         mod: /broadcaster|moderator/.test(badges) });
      }
    };
    const retry = () => {
      if (this.ws !== ws) return;
      this.connected = false; this.ws = null;
      this.log(`kick: disconnected, retrying in ${this.backoff / 1000}s`);
      setTimeout(() => this.connect(), this.backoff);
      this.backoff = Math.min(60000, this.backoff * 2);
    };
    ws.onclose = retry;
    ws.onerror = () => {};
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

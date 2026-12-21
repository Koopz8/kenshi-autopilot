'use strict';
// YouTube live chat, read-only, through the YouTube Data API with an API key.
// Set youtube.apiKey and either youtube.videoId (the live stream's id) or
// youtube.channelId (we look for the channel's current live stream; that
// search is expensive on the daily quota, so it runs at most every 10 min).
// The free quota is 10,000 units a day and each chat poll costs about 5, so the
// poll interval defaults to 20 s (~4,300 polls a day). Replies don't go to
// YouTube chat; YouTube viewers see their results on the overlay.
class YouTube {
  constructor(cfg, onMessage, log) {
    this.cfg = cfg || {}; this.onMessage = onMessage; this.log = log;
    this.platform = 'youtube';
    this.liveChatId = null; this.pageToken = null; this.connected = false; this.lastSearch = 0; this.first = true;
    this.canSend = false;
  }
  start() {
    if (!this.cfg.apiKey || (!this.cfg.videoId && !this.cfg.channelId)) return;
    this.loop();
  }
  async api(pathq) {
    const r = await fetch(`https://www.googleapis.com/youtube/v3/${pathq}&key=${encodeURIComponent(this.cfg.apiKey)}`);
    const j = await r.json();
    if (j.error) throw new Error(j.error.message);
    return j;
  }
  async findChat() {
    let vid = this.cfg.videoId;
    if (!vid) {
      if (Date.now() - this.lastSearch < 600000) return null;
      this.lastSearch = Date.now();
      const s = await this.api(`search?part=id&channelId=${encodeURIComponent(this.cfg.channelId)}&eventType=live&type=video&maxResults=1`);
      vid = s.items && s.items[0] && s.items[0].id.videoId;
      if (!vid) return null;
    }
    const v = await this.api(`videos?part=liveStreamingDetails&id=${encodeURIComponent(vid)}`);
    return v.items && v.items[0] && v.items[0].liveStreamingDetails && v.items[0].liveStreamingDetails.activeLiveChatId;
  }
  async loop() {
    let wait = (this.cfg.pollSeconds || 20) * 1000;
    try {
      if (!this.liveChatId) {
        this.liveChatId = await this.findChat();
        if (this.liveChatId) { this.log('youtube: found live chat'); this.first = true; }
        else wait = 60000;
      }
      if (this.liveChatId) {
        const j = await this.api(`liveChat/messages?liveChatId=${encodeURIComponent(this.liveChatId)}&part=snippet,authorDetails&maxResults=200${this.pageToken ? '&pageToken=' + this.pageToken : ''}`);
        this.connected = true;
        this.pageToken = j.nextPageToken;
        // Skip the backlog on the first poll so old messages don't place bets.
        if (!this.first) {
          for (const it of j.items || []) {
            const text = it.snippet && (it.snippet.displayMessage || (it.snippet.textMessageDetails || {}).messageText);
            if (!text) continue;
            const a = it.authorDetails || {};
            this.onMessage({ platform: 'youtube', name: a.displayName || '?', text, mod: !!(a.isChatOwner || a.isChatModerator) });
          }
        }
        this.first = false;
        if (j.pollingIntervalMillis) wait = Math.max(wait, j.pollingIntervalMillis);
      }
    } catch (e) {
      this.log('youtube: ' + e.message);
      if (/ended|not found|disabled/i.test(e.message)) { this.liveChatId = null; this.pageToken = null; }
      this.connected = false;
      wait = 60000;
    }
    setTimeout(() => this.loop(), wait);
  }
  say() {}
  status() { return { platform: 'youtube', on: !!this.cfg.apiKey, connected: this.connected, canSend: false }; }
}
module.exports = YouTube;

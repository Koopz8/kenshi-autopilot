'use strict';
// Everyone's points. Keys are "<platform>:<lowercase name>", so the same name on
// Twitch and Kick are two different people.
const { readJson, writeJson } = require('./util');

class Ledger {
  constructor(file, cfg) {
    this.file = file;
    this.cfg = cfg;
    this.users = readJson(file, {}).users || {};
    this.dirty = false;
  }
  key(platform, name) { return platform + ':' + String(name).toLowerCase(); }
  touch(platform, name, t) {
    const k = this.key(platform, name);
    let u = this.users[k];
    if (!u) {
      u = this.users[k] = { name, platform, points: this.cfg.startingPoints, lastSeen: t, wins: 0, losses: 0,
                            biggestWin: 0, totalWon: 0, joined: t };
    }
    u.name = name;
    u.lastSeen = t;
    this.dirty = true;
    return u;
  }
  get(k) { return this.users[k]; }
  add(k, pts) { const u = this.users[k]; if (u) { u.points += pts; this.dirty = true; } }
  top(n) {
    return Object.keys(this.users)
      .map(k => ({ name: this.users[k].name, platform: this.users[k].platform, points: this.users[k].points }))
      .sort((a, b) => b.points - a.points)
      .slice(0, n);
  }
  rank(k) {
    const me = this.users[k];
    if (!me) return 0;
    let r = 1;
    for (const o of Object.keys(this.users)) if (this.users[o].points > me.points) r++;
    return r;
  }
  // Nobody is left with nothing: top up broke viewers when a round opens.
  bailout() {
    for (const k of Object.keys(this.users)) {
      const u = this.users[k];
      if (u.points < this.cfg.bailoutPoints) { u.points = this.cfg.bailoutPoints; this.dirty = true; }
    }
  }
  // Points for watching: everyone who chatted recently.
  drip(t) {
    const cutoff = t - this.cfg.activeMinutes * 60000;
    for (const k of Object.keys(this.users)) {
      const u = this.users[k];
      if (u.lastSeen >= cutoff) { u.points += this.cfg.dripPoints; this.dirty = true; }
    }
  }
  save() {
    if (!this.dirty) return;
    writeJson(this.file, { users: this.users });
    this.dirty = false;
  }
}

module.exports = Ledger;

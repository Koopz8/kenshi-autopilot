'use strict';
// The show: one loop that runs forever.
//   betting  - next run announced, main bets open, the game loads underneath
//   starting - bets locked, go.txt written, waiting for the game to go live
//   live     - the autopilot plays; bets settle as things happen; flash bets
//   results  - payouts on screen, the game is closed, then the next run
// Crashes and hangs void the run (everyone refunded) and move on.
const { CATALOGUE, hasTag } = require('./markets');
const { daysElapsed, hoursElapsed } = require('./markets');
const { writeJson } = require('./util');
const { fmtPts, appendLine } = require('./util');
const path = require('path');

const MAIN_ORDER = ['hours', 'ending', 'slave', 'escape', 'first', 'death', 'limb', 'recruit', 'richer', 'fights', 'town', 'bounty'];

class Show {
  constructor(o) {
    Object.assign(this, o);   // cfg, ledger, history, planner, book, game, say, log, root
    this.phase = 'idle';
    this.phaseEndsAt = 0;
    this.run = null;
    this.ctx = null;
    this.gs = null;            // last game state for this run
    this.feed = [];
    this.lastSeq = 0;
    this.results = null;
    this.crashes = 0;
    this.paused = false;
    this.lastDrip = Date.now();
    this.flashFightFor = 0;
    this.lastUpdateSeen = 0;
    this.lastUpdateAt = 0;
  }

  post(kind, text) {
    this.feed.unshift({ t: Date.now(), kind, text });
    if (this.feed.length > 40) this.feed.length = 40;
  }

  // ---- phases ---------------------------------------------------------------
  async beginRound() {
    this.run = this.planner.next();
    const start = this.planner.starts.find(s => s.id === this.run.start.id) || { id: this.run.start.id, name: this.run.start.name };
    this.ctx = {
      run: this.run, start,
      lines: { hours: this.history.hoursLine(start), days: this.history.daysLine(start), fights: this.history.fightsLine(start) },
      base: null,
    };
    this.run.lines = this.ctx.lines;
    this.book.reset();
    this.results = null;
    this.gs = null;
    this.lastSeq = 0;
    this.wentLive = false;
    this.flashFightFor = 0;
    this.vote = null;
    this.voteId = this.voteId || 0;
    this.lastVoteAt = 0;
    this.ledger.bailout();

    // Pick this run's main markets: the two that always run, plus a rotating handful.
    const fits = MAIN_ORDER.filter(k => CATALOGUE[k] && (!CATALOGUE[k].when || CATALOGUE[k].when(start, this.run)));
    const always = fits.filter(k => CATALOGUE[k].always);  // 'when' already filtered
    const rest = fits.filter(k => !CATALOGUE[k].always).sort(() => Math.random() - 0.5)
                     .slice(0, Math.max(0, (this.cfg.marketsPerRun || 6) - always.length));
    const keys = MAIN_ORDER.filter(k => always.indexOf(k) >= 0 || rest.indexOf(k) >= 0);
    for (const k of keys) {
      const def = CATALOGUE[k];
      this.book.add(k, def, this.ctx, { prior: this.history.prior(start.id, k, def.options) });
    }

    this.phase = 'betting';
    this.phaseEndsAt = Date.now() + this.cfg.betWindowSeconds * 1000;
    this.post('system', `Run #${this.run.runId}: ${this.run.start.name}. Bets open!`);
    this.say(`BETS OPEN for run #${this.run.runId}: ${this.run.start.name} | ${this.run.squadName} (${this.run.personality}, goal: ${this.run.goalName}). ` +
             `${this.book.markets.map(m => `#${m.id} ${m.title}`).join(' ')} -> e.g. !bet 1 over 100. ${this.cfg.betWindowSeconds}s.`);
    this.log(`run ${this.run.runId}: ${this.run.start.name} (${this.run.squadName}, ${this.run.goal}, ${this.run.personality})`);
    this.launchedOk = await this.game.launch(this.run);
    if (!this.launchedOk) {
      this.launchedOk = await this.game.launch(this.run);    // one retry
      if (!this.launchedOk) return this.crash('the game would not start');
    }
  }

  lockBets(why) {
    this.book.lockMain();
    this.game.writeGo(this.run.runId);
    this.phase = 'starting';
    this.phaseEndsAt = Date.now() + this.cfg.loadTimeoutSeconds * 1000;
    const pools = this.book.markets.reduce((s, m) => s + Object.keys(m.bets).reduce((a, k) => a + m.bets[k].amount, 0), 0);
    const n = new Set([].concat(...this.book.markets.map(m => Object.keys(m.bets)))).size;
    this.post('system', `Bets locked: ${fmtPts(pools)} points from ${n} bettors`);
    this.say(`Bets are LOCKED${why ? ' (' + why + ')' : ''}. ${fmtPts(pools)} points on the line from ${n} bettors. Here we go!`);
  }

  goLive(st) {
    this.phase = 'live';
    this.liveAt = Date.now();
    this.phaseEndsAt = 0;
    this.ctx.base = { gameHours: st.gameHours || 0, stats: Object.assign({}, st.stats || {}), seq: maxSeq(st), cats: st.cats || 0 };
    this.lastSeq = this.ctx.base.seq;
    this.crashes = 0;
    this.post('system', `${this.run.squadName} set out!`);
  }

  async finish(st) {
    // Settle every main market from the final state.
    const settled = [];
    for (const m of this.book.markets) {
      if (m.state === 'settled' || m.state === 'void') continue;
      if (m.flash) {
        if (m.key === 'flashescape') settled.push(this.book.settle(m, 'no'));
        else this.book.void(m, 'run ended');
        continue;
      }
      const r = m.def.end(st, this.ctx);
      if (r == null) { this.book.void(m, 'no answer: the run broke'); continue; }
      settled.push(this.book.settle(m, r));
    }
    for (const s of settled) if (s) this.announceSettle(s);
    const days = Math.round(daysElapsed(st, this.ctx) * 10) / 10;
    const hours = Math.round(hoursElapsed(st, this.ctx) * 10) / 10;
    const reason = (st.end && st.end.reason) || 'timeout';
    const results = {};
    for (const m of this.book.markets) if (!m.flash && m.state === 'settled') results[m.key] = m.result;
    const rec = {
      runId: this.run.runId, startId: this.run.start.id, startName: this.run.start.name, squadName: this.run.squadName,
      goal: this.run.goal, personality: this.run.personality, seed: this.run.seed, endedAt: Date.now(),
      days, hours, reason, endText: (st.end && st.end.text) || '', cats: st.cats || 0,
      fightsWon: ((st.stats || {}).fightsWon || 0) - ((this.ctx.base.stats || {}).fightsWon || 0),
      deaths: (st.stats || {}).deaths || 0, results,
    };
    this.history.record(rec);
    appendLine(path.join(this.cfg.dataDir || path.join(this.root, 'data'), 'runs.jsonl'), Object.assign({ events: (st.events || []).slice(-50) }, rec));
    this.results = {
      runId: this.run.runId, start: this.run.start.name, squadName: this.run.squadName, days, hours, reason,
      text: rec.endText, markets: this.book.markets.filter(m => m.state === 'settled' && !m.flash).map(m => m.view()),
      winners: this.book.topWinners(5), records: this.history.records(),
    };
    const endLine = reason === 'wipe' ? 'WIPED OUT' : reason === 'stalled' ? 'BROKEN' : 'SURVIVED';
    this.post('system', `Run #${this.run.runId} over: ${endLine} after ${hours} game hours`);
    const w = this.results.winners[0];
    this.say(`Run #${this.run.runId} is over: ${this.run.squadName} ${endLine.toLowerCase()} after ${hours} game hours. ` +
             (w && w.net > 0 ? `Biggest winner: ${w.name} +${fmtPts(w.net)}. ` : '') + `Next run in ${this.cfg.resultsSeconds}s.`);
    this.phase = 'results';
    this.phaseEndsAt = Date.now() + this.cfg.resultsSeconds * 1000;
    this.ledger.save();
    // Kenshi stays open under the results card (closing it now left viewers a
    // black screen); kb-launch closes it when the next run starts.
  }

  async crash(why) {
    this.log(`run ${this.run && this.run.runId} voided: ${why}`);
    this.book.voidAll(why);
    if (this.run) this.history.record({ runId: this.run.runId, startId: this.run.start.id, startName: this.run.start.name, void: true, why, endedAt: Date.now() });
    this.post('system', `Run cancelled (${why}). All bets refunded.`);
    this.say(`Run #${this.run ? this.run.runId : '?'} was cancelled (${why}). Every bet was refunded.`);
    this.crashes++;
    this.results = null;
    this.phase = 'cooldown';
    // After three failures in a row, back off for a few minutes.
    this.phaseEndsAt = Date.now() + (this.crashes >= 3 ? 300 : 15) * 1000;
    await this.game.kill();
  }

  announceSettle(s) {
    if (!s) return;
    const m = s.market;
    const label = (m.options.find(o => o.key === s.opt) || {}).label || s.opt;
    this.post(m.flash ? 'flash' : 'settle', `#${m.id} ${m.title} ${label} (x${s.odds})`);
    if (s.bettors) this.say(`#${m.id} "${m.title}" -> ${label}! x${s.odds}, ${s.winners}/${s.bettors} bettors won ${fmtPts(s.paid)} points.`);
  }

  // ---- flash bets -----------------------------------------------------------
  openFlash(key, title, options, prior, sinceSeq) {
    const def = { title, options, live: () => null, end: () => null };
    const m = this.book.add(key, def, this.ctx, { flash: true, prior, since: sinceSeq,
                                                  closesAt: Date.now() + this.cfg.flashWindowSeconds * 1000 });
    m.openedAt = Date.now();
    this.post('flash', `FLASH BET #${m.id}: ${title}`);
    this.say(`FLASH BET #${m.id}: ${title} ${options.map(o => o.key).join(' / ')} | !bet ${m.id} ${options[0].key} 100 | ${this.cfg.flashWindowSeconds}s`);
    return m;
  }

  flashTick(st) {
    const t = Date.now();
    // A new fight: "will they win it?"
    if (this.cfg.flashBets && st.combat && st.combat.active && st.combat.id && st.combat.id !== this.flashFightFor &&
        !this.book.markets.some(m => m.key === 'flashfight' && (m.state === 'open' || m.state === 'locked'))) {
      this.flashFightFor = st.combat.id;
      const enemy = st.combat.enemyFaction || 'them';
      const fm = this.openFlash('flashfight', `Win this fight vs ${enemy}${st.combat.enemies ? ' (' + st.combat.enemies + ')' : ''}?`,
        [{ key: 'win', label: 'WIN', aliases: ['win', 'w', 'yes', 'y'] }, { key: 'lose', label: 'LOSE', aliases: ['lose', 'l', 'no', 'n'] }],
        this.history.prior(this.run.start.id, 'flashfight', [{ key: 'win' }, { key: 'lose' }]), this.lastSeq);
      fm.fightId = st.combat.id;
    }
    for (const m of this.book.markets) {
      if (!m.flash || (m.state !== 'open' && m.state !== 'locked')) continue;
      let res = null;
      for (const ev of st.events || []) {
        if (ev.seq <= m.since) continue;
        if (m.key === 'flashfight' && (ev.kind === 'FIGHT_WON' || ev.kind === 'FIGHT_LOST') &&
            (ev.fight == null || m.fightId == null || ev.fight === m.fightId)) { res = ev.kind === 'FIGHT_WON' ? 'win' : 'lose'; break; }
        if (m.key === 'flashescape' && ev.kind === 'ESCAPED') { res = 'yes'; break; }
      }
      // A fight over before betting closed would let late bettors cheat: void it.
      if (res && m.state === 'open' && t - m.openedAt < this.cfg.flashWindowSeconds * 1000) {
        if (Object.keys(m.bets).length) this.post('flash', `#${m.id} was over too fast: refunded`);
        this.book.void(m, 'too fast');
        continue;
      }
      if (res) { this.announceSettle(this.book.settle(m, res)); continue; }
      if (m.state === 'open' && t >= m.closesAt) this.book.lock(m);
      if (m.key === 'flashfight' && t - m.openedAt > 15 * 60000) this.book.void(m, 'no result');
      // The game settles a fight 20 s after it goes quiet, so only call it fizzled well after that.
      if (st.combat && st.combat.active) m.lastActiveAt = t;
      if (m.key === 'flashfight' && st.combat && !st.combat.active && t - m.openedAt > 3 * 60000 &&
          t - (m.lastActiveAt || m.openedAt) > 60000) this.book.void(m, 'fight fizzled');
    }
  }

  onEvents(st) {
    for (const ev of st.events || []) {
      if (ev.seq <= this.lastSeq) continue;
      this.lastSeq = ev.seq;
      this.post('game', `Day ${ev.day}: ${ev.text}`);
      // Enslaved mid-run: flash bet on breaking free.
      if (ev.kind === 'ENSLAVED' && this.cfg.flashBets &&
          !this.book.markets.some(m => (m.key === 'flashescape' || m.key === 'escape') && (m.state === 'open' || m.state === 'locked'))) {
        this.openFlash('flashescape', 'Do they break free before the run ends?', [
          { key: 'yes', label: 'ESCAPE', aliases: ['yes', 'y', 'escape', 'free'] },
          { key: 'no', label: 'STAY CHAINED', aliases: ['no', 'n', 'stay', 'chained'] }],
          this.history.prior(this.run.start.id, 'flashescape', [{ key: 'yes' }, { key: 'no' }]), ev.seq);
      }
    }
  }

  // ---- chat votes: viewers steer the squad's goal ------------------------------
  voteOptions(st) {
    const meitou = st && st.client === 'meitou';
    const goals = meitou ? ['rich', 'army', 'strong', 'conquer', 'fate'] : ['rich', 'strong', 'conquer', 'explore'];
    return goals;
  }

  voteTick(st) {
    if (!this.cfg.votes) return;
    const t = Date.now();
    if (!this.vote) {
      const every = this.cfg.voteEveryMinutes * 60000;
      if (t - this.liveAt < this.cfg.voteFirstAfterMinutes * 60000 || (this.lastVoteAt && t - this.lastVoteAt < every)) return;
      this.vote = { id: ++this.voteId, options: this.voteOptions(st), ballots: {}, closesAt: t + this.cfg.voteWindowSeconds * 1000 };
      this.post('vote', `CHAT VOTE: what should ${this.run.squadName} do next? !vote ${this.vote.options.join(' / ')}`);
      this.say(`CHAT VOTE: pick ${this.run.squadName}'s new goal! !vote ${this.vote.options.join(' / ')} (${this.cfg.voteWindowSeconds}s)`);
      return;
    }
    if (t < this.vote.closesAt) return;
    const tally = this.voteTally();
    const n = Object.keys(this.vote.ballots).length;
    this.lastVoteAt = t;
    if (n) {
      const win = tally[0].key;
      const GOAL = { rich: 'GET_RICH', army: 'BUILD_AN_ARMY', strong: 'GET_STRONG', conquer: 'CONQUER', fate: 'FATE', explore: 'EXPLORE' };
      writeJson(require('path').join(this.game.dir, 'vote.json'), { voteId: this.vote.id + this.run.runId * 1000, goal: GOAL[win], by: 'Chat' });
      this.post('vote', `Chat chose: ${win.toUpperCase()} (${tally[0].votes}/${n} votes)`);
      this.say(`Chat has spoken: new goal ${win.toUpperCase()} (${tally[0].votes} of ${n} votes).`);
    }
    this.lastVote = { options: tally, total: n, at: t };
    this.vote = null;
  }

  castVote(userKey, word) {
    if (!this.vote) return false;
    word = String(word || '').toLowerCase();
    const alias = { money: 'rich', cats: 'rich', gold: 'rich', train: 'strong', fight: 'conquer', war: 'conquer', recruit: 'army',
                    squad: 'army', random: 'fate', chaos: 'fate', wander: 'explore', travel: 'explore' };
    word = alias[word] || word;
    if (this.vote.options.indexOf(word) < 0) return false;
    this.vote.ballots[userKey] = word;
    return true;
  }

  voteTally() {
    const c = {};
    for (const o of this.vote.options) c[o] = 0;
    for (const k of Object.keys(this.vote.ballots)) c[this.vote.ballots[k]]++;
    return this.vote.options.map(k => ({ key: k, votes: c[k] })).sort((a, b) => b.votes - a.votes);
  }

  // ---- the loop ---------------------------------------------------------------
  async tick() {
    if (this.busy) return;
    this.busy = true;
    try { await this.step(); } catch (e) { this.log('show error: ' + (e.stack || e.message)); }
    this.busy = false;
  }

  async step() {
    const t = Date.now();
    if (t - this.lastDrip >= this.cfg.dripMinutes * 60000) { this.lastDrip = t; this.ledger.drip(t); }

    if (this.phase === 'idle' || ((this.phase === 'results' || this.phase === 'cooldown') && t >= this.phaseEndsAt)) {
      if (this.paused) { this.phase = 'paused'; await this.game.kill(); return; }
      return this.beginRound();
    }
    if (this.phase === 'paused') { if (!this.paused) this.phase = 'idle'; return; }

    let st = this.game.readState();
    if (st && st.runId !== this.run.runId) st = null;
    if (st) {
      this.gs = st;
      if (st.updated !== this.lastUpdateSeen) { this.lastUpdateSeen = st.updated; this.lastUpdateAt = t; }
    }

    if (this.phase === 'betting') {
      if (st && st.phase === 'ended') return this.crash((st.end && st.end.text) || 'the run never started');
      if (st && st.phase === 'live') this.lockBets('the run already started');
      else if (t >= this.phaseEndsAt) this.lockBets();
      else return;
    }
    if (this.phase === 'starting') {
      if (st && st.phase === 'ended' && !this.wentLive) return this.crash((st.end && st.end.text) || 'the run never started');
      if (st && st.phase === 'live') { this.wentLive = true; this.goLive(st); }
      else if (t >= this.phaseEndsAt) return this.crash('the game took too long to load');
      else if (this.cfg.sim && !this.game.alive() && t - (this.phaseEndsAt - this.cfg.loadTimeoutSeconds * 1000) > 5000) return this.crash('the game closed');
      else return;
    }
    if (this.phase === 'live') {
      if (!st || t - this.lastUpdateAt > this.cfg.staleSeconds * 1000) {
        if (t - this.lastUpdateAt > this.cfg.staleSeconds * 1000) {
          // A client that pauses itself when its time is up (Meitou) can stop writing
          // before its "ended" state lands: if the last state was at the time limit,
          // it's a finished run, not a hang.
          const last = this.gs, limit = (this.run.maxRealMinutes || 0) * 60;
          if (last && last.runId === this.run.runId && limit && (last.realSeconds || 0) >= limit - 10)
            return this.finish(Object.assign({}, last, { phase: 'ended', end: last.end || { reason: 'timeout', text: "Time's up. The run is over" } }));
          return this.crash('the game stopped responding');
        }
        return;
      }
      this.onEvents(st);
      for (const m of this.book.markets) {
        if (m.flash || m.state !== 'locked') continue;
        const r = m.def.live(st, this.ctx);
        if (r) this.announceSettle(this.book.settle(m, r));
      }
      this.flashTick(st);
      this.voteTick(st);
      if (st.phase === 'ended' || st.end) {
        if (st.end && st.end.reason === 'stalled' && t - this.liveAt < 90000) return this.crash(st.end.text || 'the run broke at the start');
        return this.finish(st);
      }
    }
  }

  // Operator controls (from the admin page or a mod in chat).
  skip() { if (this.phase === 'live' || this.phase === 'starting' || this.phase === 'betting') return this.crash('skipped by the host'); }

  view() {
    const g = this.gs;
    const base = this.ctx && this.ctx.base;
    return {
      phase: this.phase, phaseEndsAt: this.phaseEndsAt, now: Date.now(), paused: this.paused,
      run: this.run && {
        runId: this.run.runId, start: this.run.start.name, blurb: this.run.blurb, squadName: this.run.squadName,
        goal: this.run.goalName, personality: this.run.personality, doctrine: this.run.doctrine, tags: this.run.tags,
        squadSize: this.run.squadSize, lines: this.run.lines, maxRealMinutes: this.run.maxRealMinutes,
      },
      game: g && {
        phase: g.phase, day: base ? Math.floor(daysElapsed(g, this.ctx)) + 1 : 1,
        hours: base ? Math.floor(hoursElapsed(g, this.ctx)) : 0, fate: g.fate || null,
        daysElapsed: base ? Math.round(daysElapsed(g, this.ctx) * 10) / 10 : 0,
        squad: g.squad, cats: g.cats, catsStart: g.catsStart, location: g.location, activity: g.activity,
        enslaved: g.enslaved, combat: g.combat, goal: g.goal, stats: g.stats, realSeconds: g.realSeconds,
      },
      markets: this.book.markets.filter(m => m.state !== 'void' || Date.now() - (m.openedAt || 0) < 20000).map(m => m.view()),
      queue: this.planner.queue.map(q => ({ start: q.start.name, blurb: q.blurb, squadName: q.squadName, goal: q.goalName, personality: q.personality })),
      feed: this.feed.slice(0, 12),
      vote: this.vote ? { options: this.voteTally(), total: Object.keys(this.vote.ballots).length, closesAt: this.vote.closesAt } : null,
      results: this.results,
      top: this.ledger.top(10),
      records: this.history.records(),
    };
  }
}

function maxSeq(st) { return (st.events || []).reduce((a, e) => Math.max(a, e.seq || 0), 0); }

module.exports = Show;

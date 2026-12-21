'use strict';
// Bet markets. Each run gets a handful of "main" markets (open before the run
// starts) and "flash" markets that open live when something happens
// (a fight breaks out, the squad gets enslaved).
//
// Every market is pari-mutuel: winners split the losers' points in proportion
// to their stake. The house adds a small seed to every option, weighted by how
// often that outcome has really happened, so the odds make sense with only one
// or two bettors. The seed is never paid out.

const { round2 } = require('./util');

const YES_NO = [
  { key: 'yes', label: 'YES', aliases: ['y', 'yes', 'yeah', 'true'] },
  { key: 'no',  label: 'NO',  aliases: ['n', 'no', 'nope', 'false'] },
];

// ---- helpers reading the game's state.json --------------------------------
const S = (st, k) => (st && st.stats && st.stats[k]) || 0;
const grew = (st, ctx, k) => S(st, k) > ((ctx.base && ctx.base.stats && ctx.base.stats[k]) || 0);
const hoursElapsed = (st, ctx) => Math.max(0, (st.gameHours || 0) - (ctx.base ? ctx.base.gameHours : 0));
const daysElapsed = (st, ctx) => hoursElapsed(st, ctx) / 24;
const fmtLine = x => (Math.round(x * 2) / 2).toFixed(1);

// ---- the catalogue ---------------------------------------------------------
// when(start, run) decides whether the market fits this run.
// live(st, ctx) returns an option key once the outcome is certain, or null.
// end(st, ctx) returns the final option key (called once the run has ended).
const CATALOGUE = {
  hours: {
    always: true,
    title: ctx => `Still alive after ${fmtLine(ctx.lines.hours)} game hours?`,
    options: [
      { key: 'over',  label: 'ALIVE',  aliases: ['over', 'o', 'yes', 'y', 'alive', 'longer', 'more'] },
      { key: 'under', label: 'DEAD BY THEN', aliases: ['under', 'u', 'no', 'n', 'dead', 'shorter', 'less'] },
    ],
    live: (st, ctx) => hoursElapsed(st, ctx) > ctx.lines.hours ? 'over' : null,
    end:  (st, ctx) => {
      // A run that times out with someone alive outlasted any line it reached;
      // a wipe or a broken squad only counts the hours it actually lived.
      if (hoursElapsed(st, ctx) > ctx.lines.hours) return 'over';
      // A stalled ("broken") run didn't die short of the line: no answer, refund.
      if (st.end && st.end.reason === 'stalled') return null;
      return 'under';
    },
  },
  ending: {
    always: true,
    title: () => 'How does the run end?',
    options: [
      { key: 'survive', label: 'SURVIVES', aliases: ['survive', 'survives', 's', 'live', 'lives', 'win', 'timeout'] },
      { key: 'wipe',    label: 'WIPED OUT', aliases: ['wipe', 'w', 'dead', 'die', 'dies', 'death'] },
      { key: 'stalled', label: 'BROKEN', aliases: ['broken', 'stalled', 'stuck', 'b', 'chains', 'lost'] },
    ],
    live: () => null,
    end: st => {
      const r = st.end && st.end.reason;
      return r === 'wipe' ? 'wipe' : r === 'stalled' ? 'stalled' : 'survive';
    },
  },
  slave: {
    when: start => !hasTag(start, 'enslaved'),
    title: () => 'Gets enslaved?',
    options: YES_NO,
    live: (st, ctx) => grew(st, ctx, 'enslavedCount') ? 'yes' : null,
    end: () => 'no',
  },
  escape: {
    always: true,
    when: start => hasTag(start, 'enslaved'),
    title: () => 'Breaks free from slavery?',
    options: YES_NO,
    live: (st, ctx) => grew(st, ctx, 'escapes') ? 'yes' : null,
    end: () => 'no',
  },
  death: {
    when: start => (start.squadSize || 1) > 1,
    title: () => 'Does anyone die?',
    options: YES_NO,
    live: (st, ctx) => grew(st, ctx, 'deaths') ? 'yes' : null,
    end: st => (st.end && st.end.reason === 'wipe') ? 'yes' : 'no',
  },
  limb: {
    title: () => 'Loses a limb?',
    options: YES_NO,
    live: (st, ctx) => grew(st, ctx, 'limbsLost') ? 'yes' : null,
    end: () => 'no',
  },
  recruit: {
    title: () => 'Recruits someone?',
    options: YES_NO,
    live: (st, ctx) => grew(st, ctx, 'recruits') ? 'yes' : null,
    end: () => 'no',
  },
  richer: {
    title: () => 'Ends with more cats than it started?',
    options: YES_NO,
    live: () => null,
    end: st => ((st.cats || 0) > (st.catsStart || 0)) ? 'yes' : 'no',
  },
  fights: {
    title: ctx => `Wins ${ctx.lines.fights}+ fights?`,
    options: YES_NO,
    live: (st, ctx) => (S(st, 'fightsWon') - ((ctx.base.stats || {}).fightsWon || 0)) >= ctx.lines.fights ? 'yes' : null,
    end: () => 'no',
  },
  first: {
    title: () => 'What happens first?',
    options: [
      { key: 'fight',    label: 'A FIGHT',  aliases: ['fight', 'f', 'combat', 'brawl'] },
      { key: 'recruit',  label: 'A RECRUIT', aliases: ['recruit', 'r', 'friend', 'join'] },
      { key: 'enslaved', label: 'ENSLAVED', aliases: ['enslaved', 'slave', 'e', 'chains'] },
      { key: 'none',     label: 'NONE',     aliases: ['none', 'nothing', 'x'] },
    ],
    when: start => !hasTag(start, 'enslaved'),
    live: (st, ctx) => {
      for (const ev of (st.events || [])) {
        if (ev.seq <= ctx.base.seq) continue;
        if (ev.kind === 'FIGHT_WON' || ev.kind === 'FIGHT_LOST') return 'fight';
        if (ev.kind === 'RECRUIT') return 'recruit';
        if (ev.kind === 'ENSLAVED') return 'enslaved';
      }
      return null;
    },
    end: () => 'none',
  },
  town: {
    when: (start, run) => run.goal === 'CONQUER',
    title: () => 'Takes over a town?',
    options: YES_NO,
    live: (st, ctx) => grew(st, ctx, 'townsTaken') ? 'yes' : null,
    end: () => 'no',
  },
  bounty: {
    when: (start, run) => run.goal === 'GET_RICH' || run.fightTargets === 'bounties',
    title: () => 'Cashes in a bounty?',
    options: YES_NO,
    live: (st, ctx) => grew(st, ctx, 'bounties') ? 'yes' : null,
    end: () => 'no',
  },
};

function hasTag(start, t) { return (start.tags || []).indexOf(t) >= 0; }

class Market {
  constructor(id, key, def, ctx, opts) {
    this.id = id;                 // the number viewers type: !bet 2 yes 100
    this.key = key;
    this.def = def;
    this.title = typeof def.title === 'function' ? def.title(ctx) : def.title;
    this.options = def.options;
    this.flash = !!(opts && opts.flash);
    this.state = 'open';          // open -> locked -> settled | void
    this.bets = {};               // userKey -> { opt, amount, name }
    this.result = null;
    this.closesAt = (opts && opts.closesAt) || 0;
    this.prior = (opts && opts.prior) || evenPrior(this.options);
    this.houseSeed = (opts && opts.houseSeed) || 500;
    this.since = (opts && opts.since) || 0;     // for flash markets: event seq it opened at
  }

  findOption(word) {
    word = String(word || '').toLowerCase();
    for (const o of this.options) if (o.key === word || (o.aliases || []).indexOf(word) >= 0) return o.key;
    return null;
  }

  pools() {
    const out = {};
    for (const o of this.options) out[o.key] = { points: 0, count: 0 };
    for (const k of Object.keys(this.bets)) {
      const b = this.bets[k];
      out[b.opt].points += b.amount;
      out[b.opt].count++;
    }
    let total = 0;
    for (const o of this.options) total += out[o.key].points + this.houseSeed * this.prior[o.key];
    for (const o of this.options) {
      const side = out[o.key].points + this.houseSeed * this.prior[o.key];
      out[o.key].odds = side > 0 ? Math.max(1.05, round2(total / side)) : 1;
    }
    return out;
  }

  view() {
    const p = this.pools();
    return {
      id: this.id, key: this.key, title: this.title, flash: this.flash, state: this.state,
      result: this.result, closesAt: this.closesAt,
      options: this.options.map(o => ({ key: o.key, label: o.label, points: p[o.key].points,
                                        count: p[o.key].count, odds: p[o.key].odds })),
      bettors: Object.keys(this.bets).length,
    };
  }
}

function evenPrior(options) {
  const p = {};
  for (const o of options) p[o.key] = 1 / options.length;
  return p;
}

module.exports = { CATALOGUE, Market, daysElapsed, hoursElapsed, hasTag, evenPrior };

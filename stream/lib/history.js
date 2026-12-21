'use strict';
// Past runs: used for fair odds (priors), self-tuning lines, and the records
// shown on stream ("longest run", "most cats", per-start win rates).
const { readJson, writeJson } = require('./util');

// Rough guesses used until there are real runs to learn from.
const DEFAULT_PRIORS = {
  hours:   { over: 0.5, under: 0.5 },
  ending:  { survive: 0.45, wipe: 0.3, stalled: 0.25 },
  slave:   { yes: 0.3, no: 0.7 },
  escape:  { yes: 0.35, no: 0.65 },
  death:   { yes: 0.45, no: 0.55 },
  limb:    { yes: 0.25, no: 0.75 },
  recruit: { yes: 0.5, no: 0.5 },
  richer:  { yes: 0.5, no: 0.5 },
  fights:  { yes: 0.45, no: 0.55 },
  first:   { fight: 0.6, recruit: 0.2, enslaved: 0.1, none: 0.1 },
  town:    { yes: 0.15, no: 0.85 },
  bounty:  { yes: 0.35, no: 0.65 },
  flashfight: { win: 0.55, lose: 0.45 },
  flashescape: { yes: 0.35, no: 0.65 },
};

class History {
  constructor(file) {
    this.file = file;
    const d = readJson(file, {});
    this.runs = d.runs || [];
    this.nextRunId = d.nextRunId || (this.runs.length ? this.runs[this.runs.length - 1].runId + 1 : 1);
  }
  save() { writeJson(this.file, { nextRunId: this.nextRunId, runs: this.runs.slice(-2000) }); }
  takeRunId() { const id = this.nextRunId++; this.save(); return id; }

  record(r) { this.runs.push(r); this.save(); }

  forStart(id) { return this.runs.filter(r => r.startId === id && !r.void); }

  prior(startId, key, options) {
    const base = DEFAULT_PRIORS[key] || {};
    const counts = {};
    for (const o of options) counts[o.key] = (base[o.key] != null ? base[o.key] : 1 / options.length) * 4; // 4 pseudo-runs of the guess
    for (const r of this.runs) {
      if (r.void || !r.results || r.results[key] == null) continue;
      const w = r.startId === startId ? 1 : 0.25;
      if (counts[r.results[key]] != null) counts[r.results[key]] += w;
    }
    const tot = Object.keys(counts).reduce((s, k) => s + counts[k], 0);
    const p = {};
    for (const o of options) p[o.key] = Math.min(0.92, Math.max(0.04, counts[o.key] / tot));
    // renormalise after the clamp
    const t2 = Object.keys(p).reduce((s, k) => s + p[k], 0);
    for (const k of Object.keys(p)) p[k] /= t2;
    return p;
  }

  // Over/under line for game hours survived: the start's own line until five
  // real runs, then their median, on a half hour so there's no push.
  hoursLine(start) {
    const past = this.forStart(start.id).map(r => r.hours).filter(d => typeof d === 'number').sort((a, b) => a - b);
    let line = (start.lines && start.lines.hours) || 16;
    if (past.length >= 5) line = past[Math.floor(past.length / 2)];
    return Math.max(1.5, Math.floor(line) + 0.5);
  }

  // Over/under line for days lasted: the start's own estimate until there are
  // five real runs, then the median, always on a half day so there's no push.
  daysLine(start) {
    const past = this.forStart(start.id).map(r => r.days).filter(d => typeof d === 'number').sort((a, b) => a - b);
    let line = (start.lines && start.lines.days) || 4;
    if (past.length >= 5) line = past[Math.floor(past.length / 2)];
    return Math.max(0.5, Math.floor(line) + 0.5);
  }

  fightsLine(start) {
    const past = this.forStart(start.id).map(r => r.fightsWon).filter(d => typeof d === 'number').sort((a, b) => a - b);
    let line = (start.lines && start.lines.fights) || 2;
    if (past.length >= 5) line = Math.max(1, past[Math.floor(past.length / 2)]);
    return Math.max(1, Math.round(line));
  }

  records() {
    const real = this.runs.filter(r => !r.void);
    const best = (f) => real.reduce((b, r) => (f(r) > (b ? f(b) : -Infinity) ? r : b), null);
    const longest = best(r => r.hours || (r.days || 0) * 24);
    const richest = best(r => r.cats || 0);
    const starts = {};
    for (const r of real) {
      const s = starts[r.startId] || (starts[r.startId] = { name: r.startName, runs: 0, survived: 0 });
      s.runs++;
      if (r.reason === 'timeout') s.survived++;
    }
    return {
      runs: real.length,
      longest: longest && { runId: longest.runId, start: longest.startName, squad: longest.squadName, days: longest.days, hours: longest.hours },
      richest: richest && { runId: richest.runId, start: richest.startName, squad: richest.squadName, cats: richest.cats },
      starts,
    };
  }
}

module.exports = { History, DEFAULT_PRIORS };

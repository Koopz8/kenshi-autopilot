'use strict';
// Plans upcoming runs: which start, what goal and personality, a squad name,
// and a seed. Viewers can see the next few runs on stream, so bettors can
// plan ahead ("Rock Bottom is up next, I'm saving for that").
const { rng } = require('./util');

const GOALS = ['GET_STRONG', 'GET_RICH', 'CONQUER', 'EXPLORE'];
const GOAL_NAMES = { GET_STRONG: 'Get strong', GET_RICH: 'Get rich', CONQUER: 'Conquer', EXPLORE: 'Explore' };
const TARGETS = { GET_STRONG: 'fair', GET_RICH: 'bounties', CONQUER: 'patrols', EXPLORE: 'any' };

// Personalities: a twist on the doctrine sliders so the same start plays
// differently. Each is a nudge on top of the goal's own leaning.
const PERSONALITIES = [
  { name: 'Bloodthirsty', d: { aggression: +0.35, caution: -0.3 } },
  { name: 'Cowardly',     d: { aggression: -0.3, caution: +0.35 } },
  { name: 'Greedy',       d: { greed: +0.4 } },
  { name: 'Wanderlust',   d: { curiosity: +0.4 } },
  { name: 'Ride or die',  d: { loyalty: +0.4, caution: -0.1 } },
  { name: 'Every man for himself', d: { loyalty: -0.4 } },
  { name: 'Chaotic',      d: { improvisation: +0.45 } },
  { name: 'By the book',  d: { improvisation: -0.35, caution: +0.1 } },
  { name: 'Glass cannon', d: { aggression: +0.45, caution: -0.45 } },
  { name: 'Pacifist',     d: { aggression: -0.45 }, goal: 'EXPLORE' },
  { name: 'Mercenary',    d: { greed: +0.3, aggression: +0.2 }, goal: 'GET_RICH' },
  { name: 'Warlord',      d: { aggression: +0.3, loyalty: +0.2 }, goal: 'CONQUER' },
  { name: 'Disciplined',  d: { caution: +0.15, loyalty: +0.2 }, goal: 'GET_STRONG' },
];

const GOAL_LEAN = {
  GET_STRONG: { aggression: 0.5, caution: 0.55, greed: 0.3, curiosity: 0.4, loyalty: 0.7, improvisation: 0.4 },
  GET_RICH:   { aggression: 0.4, caution: 0.6,  greed: 0.85, curiosity: 0.5, loyalty: 0.5, improvisation: 0.5 },
  CONQUER:    { aggression: 0.85, caution: 0.25, greed: 0.4, curiosity: 0.4, loyalty: 0.6, improvisation: 0.5 },
  EXPLORE:    { aggression: 0.2, caution: 0.6,  greed: 0.5, curiosity: 0.9, loyalty: 0.6, improvisation: 0.7 },
};

const ADJ = ['Rusty', 'Hungry', 'Sandblind', 'Broken', 'Lucky', 'Cursed', 'Barefoot', 'Howling', 'Dusty', 'Grim',
  'Sunburnt', 'Limbless', 'Wretched', 'Iron', 'Feral', 'Starving', 'Bloody', 'Ashen', 'Crooked', 'Unwashed',
  'Penniless', 'Shackled', 'Stubborn', 'Doomed', 'Restless', 'Hollow', 'Gutless', 'Fearless'];
const NOUN = ['Dogs', 'Drifters', 'Beaks', 'Rats', 'Wanderers', 'Nobodies', 'Scrappers', 'Vultures', 'Hounds',
  'Ronin', 'Outcasts', 'Jackals', 'Pilgrims', 'Bonedogs', 'Strays', 'Leeches', 'Sinners', 'Mongrels', 'Ghouls',
  'Fools', 'Survivors', 'Lepers', 'Locusts', 'Scavengers'];

function clamp01(x) { return Math.max(0, Math.min(1, x)); }

class Planner {
  constructor(cfg, history, starts) {
    this.cfg = cfg;
    this.history = history;
    this.starts = starts;
    this.queue = [];
    this.recent = this.history.runs.slice(-10).map(r => r.startId);
  }

  setStarts(starts) { this.starts = starts; }

  fill() {
    while (this.queue.length < (this.cfg.queueLength || 3)) this.queue.push(this.make());
  }

  next() {
    this.fill();
    const r = this.queue.shift();
    this.recent.push(r.start.id);
    if (this.recent.length > 20) this.recent.shift();
    this.fill();
    return r;
  }

  pickStart(R) {
    const avoid = Math.min(this.cfg.noRepeatWithin || 5, Math.max(0, this.starts.length - 1));
    const blocked = this.recent.slice(-avoid).concat(this.queue.map(q => q.start.id));
    let pool = this.starts.filter(s => s.enabled !== false && blocked.indexOf(s.id) < 0);
    if (!pool.length) pool = this.starts.filter(s => s.enabled !== false);
    // Starts that have been played less get a bit more weight.
    return R.weighted(pool.map(s => ({ v: s, w: (s.weight || 1) / (1 + 0.15 * this.history.forStart(s.id).length) })));
  }

  make() {
    const seed = (Math.random() * 0x7fffffff) >>> 0;
    const R = rng(seed);
    const start = this.pickStart(R);
    const pers = R.pick(PERSONALITIES);
    const goal = pers.goal || (start.goals && start.goals.length ? R.pick(start.goals) : R.pick(GOALS));
    const lean = GOAL_LEAN[goal];
    const doctrine = {};
    for (const k of Object.keys(lean)) {
      doctrine[k] = clamp01(lean[k] + (pers.d[k] || 0) + (R() - 0.5) * 0.3);
      doctrine[k] = Math.round(doctrine[k] * 100) / 100;
    }
    const templates = start.templates || [];
    const runId = this.history.takeRunId();
    return {
      runId,
      start: { id: start.id, name: start.name },
      blurb: start.blurb || '',
      tags: start.tags || [],
      squadSize: start.squadSize || 1,
      template: templates.length ? R.pick(templates) : null,
      save: this.cfg.liveSaveName || 'kb_live',
      seed,
      goal,
      goalName: GOAL_NAMES[goal],
      personality: pers.name,
      doctrine,
      fightTargets: TARGETS[goal],
      // Which game plays it: 're_kenshi' (Kenshi + RE_Kenshi plugin) or 'meitou'.
      // Per-client speed/length: Meitou snaps speed to 1/2/5, so it runs at 2 for
      // longer to cover the same ~33 game hours the hour lines assume.
      client: this.cfg.client || 're_kenshi',
      gameSpeed: start.gameSpeed || this.clientCfg().gameSpeed || this.cfg.gameSpeed || 3,
      maxRealMinutes: start.maxRealMinutes || this.clientCfg().maxRealMinutes || this.cfg.maxRealMinutes || 35,
      maxGameDays: start.maxGameDays || this.cfg.maxGameDays || 15,
      squadName: 'The ' + R.pick(ADJ) + ' ' + R.pick(NOUN),
    };
  }
}

Planner.prototype.clientCfg = function () {
  return ((this.cfg.clients || {})[this.cfg.client || 're_kenshi']) || {};
};

module.exports = { Planner, GOAL_NAMES, PERSONALITIES };

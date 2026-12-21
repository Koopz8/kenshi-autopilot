'use strict';
// Stand-in for Kenshi + the plugin, for testing the stream without the game.
// Reads run.json, writes state.json like the plugin does: loading -> ready ->
// (waits for go.txt) -> live -> ended. One real second = <speed> game minutes.
//   node sim/fake-game.js <kenshibets dir> [speed]
const fs = require('fs');
const path = require('path');
const dir = process.argv[2];
const speed = parseFloat(process.argv[3] || '60');
const run = JSON.parse(fs.readFileSync(path.join(dir, 'run.json'), 'utf8'));
let seed = run.seed >>> 0;
const R = () => { seed = (seed * 1664525 + 1013904223) >>> 0; return seed / 4294967296; };

const names = ['Pato', 'Beep', 'Ruka', 'Hobbs', 'Kang', 'Mira', 'Tosh', 'Lyle', 'Ghost', 'Sadie'];
const size = run.squadSize || 1;
const st = {
  runId: run.runId, phase: 'loading', updated: 0, realSeconds: 0, gameDay: 1, gameHours: 0, client: 'sim',
  squad: { size, alive: size, down: 0, dead: 0, enslaved: 0, maxSize: size,
           members: names.slice(0, size).map(n => ({ name: n, alive: true, down: false, enslaved: false, limbsMissing: 0, hp01: 1 })) },
  cats: (run.tags || []).indexOf('poor') >= 0 ? 0 : 1000, catsStart: 0, enslaved: (run.tags || []).indexOf('enslaved') >= 0,
  stats: { fightsWon: 0, fightsLost: 0, deaths: 0, recruits: 0, captures: 0, bounties: 0, slavesSold: 0, townsTaken: 0,
           enslavedCount: 0, escapes: 0, limbsLost: 0, knockouts: 0 },
  location: 'The Hub', activity: 'Waking up', goal: run.goalName || run.goal,
  combat: { active: false, id: 0, enemyFaction: '', enemies: 0 },
  events: [], end: null,
};
st.catsStart = st.cats;
if (st.enslaved) st.squad.members.forEach(m => { m.enslaved = true; });
let lastVote = 0;
let seq = 0, t0 = Date.now(), liveAt = 0, fightLeft = 0;
const ev = (kind, text, extra) => { st.events.push(Object.assign({ seq: ++seq, day: st.gameDay, kind, text }, extra || {})); if (st.events.length > 50) st.events.shift(); };
const write = () => {
  st.updated = Math.floor(Date.now() / 1000);
  st.realSeconds = Math.floor((Date.now() - t0) / 1000);
  const tmp = path.join(dir, 'state.json.tmp');
  fs.writeFileSync(tmp, JSON.stringify(st));
  fs.renameSync(tmp, path.join(dir, 'state.json'));
};
const towns = ['Squin', 'The Hub', 'Stack', 'Shark', 'Mongrel', 'Admag', 'Waystation', 'Black Scratch'];
const living = () => st.squad.members.filter(m => m.alive);

function step() {
  const goFile = path.join(dir, 'go.txt');
  if (st.phase === 'loading' && Date.now() - t0 > 4000) st.phase = 'ready';
  if (st.phase === 'ready') {
    try { if (fs.readFileSync(goFile, 'utf8').trim() === String(run.runId)) { st.phase = 'live'; liveAt = Date.now(); ev('OTHER', `${run.squadName} set out`); } } catch (e) {}
  }
  if (st.phase === 'live') {
    try { const v = JSON.parse(fs.readFileSync(path.join(dir, 'vote.json'), 'utf8')); if (v.voteId !== lastVote) { lastVote = v.voteId; st.goal = v.goal; ev('VOTE', `Chat set the goal to ${v.goal}`); } } catch (e) {}
    st.gameHours += speed / 60;
    st.gameDay = 1 + Math.floor(st.gameHours / 24);
    const r = R();
    if (st.combat.active) {
      if (--fightLeft <= 0) {
        st.combat.active = false;
        const pWin = st.enslaved ? 0.2 : 0.55;
        if (R() < pWin) { st.stats.fightsWon++; ev('FIGHT_WON', `Beat the ${st.combat.enemyFaction}`, { fight: st.combat.id }); if (R() < 0.3) { st.stats.captures++; ev('CAPTURE', 'Carried off a knocked-out bandit'); } }
        else {
          st.stats.fightsLost++; ev('FIGHT_LOST', `Lost to the ${st.combat.enemyFaction}`, { fight: st.combat.id });
          const m = living()[Math.floor(R() * living().length)];
          if (m && R() < 0.35) { m.alive = false; st.stats.deaths++; ev('DEATH', `${m.name} died`); }
          else if (m && R() < 0.3) { m.limbsMissing++; st.stats.limbsLost++; ev('LIMB_LOST', `${m.name} lost an arm`); }
          if (!st.enslaved && R() < 0.25 && living().length) { st.enslaved = true; st.stats.enslavedCount++; living().forEach(x => { x.enslaved = true; }); ev('ENSLAVED', 'The squad was taken as slaves'); }
        }
      }
    } else if (r < 0.06) {
      st.combat = { active: true, id: st.combat.id + 1, enemyFaction: ['Dust Bandits', 'Hungry Bandits', 'Holy Nation patrol', 'Starving Vagrants', 'Beak Things'][Math.floor(R() * 5)], enemies: 2 + Math.floor(R() * 8) };
      fightLeft = 3 + Math.floor(R() * 8);
      ev('FIGHT_START', `Fight #${st.combat.id} vs ${st.combat.enemyFaction}`, { fight: st.combat.id });
      st.activity = 'Fighting ' + st.combat.enemyFaction;
    } else if (r < 0.08 && !st.enslaved) { st.stats.recruits++; const n = names[st.squad.members.length % names.length] + (st.squad.members.length >= 10 ? '2' : ''); st.squad.members.push({ name: n, alive: true, down: false, enslaved: false, limbsMissing: 0, hp01: 1 }); ev('RECRUIT', `${n} joined the squad`); }
    else if (r < 0.11 && !st.enslaved) { st.location = towns[Math.floor(R() * towns.length)]; ev('ARRIVED', `Arrived at ${st.location}`); st.activity = 'Trading in ' + st.location; }
    else if (r < 0.13 && !st.enslaved) { const c = Math.floor(R() * 800); st.cats += c; ev('LOOT', `Looted ${c} cats worth`); }
    else if (r < 0.14 && st.enslaved) { st.enslaved = false; st.stats.escapes++; living().forEach(x => { x.enslaved = false; }); ev('ESCAPED', 'Broke out of the slave camp'); }
    else if (!st.enslaved) st.activity = 'Walking to ' + towns[Math.floor(R() * towns.length)];
    st.squad.size = st.squad.members.length;
    st.squad.maxSize = Math.max(st.squad.maxSize, st.squad.size);
    st.squad.alive = living().length;
    st.squad.dead = st.squad.size - st.squad.alive;
    st.squad.enslaved = living().filter(m => m.enslaved).length;
    const realMin = (Date.now() - liveAt) / 60000;
    if (!st.squad.alive) st.end = { reason: 'wipe', day: st.gameDay, text: 'Everyone is dead' };
    else if (st.gameHours / 24 >= (run.maxGameDays || 15) || realMin >= (run.maxRealMinutes || 35)) st.end = { reason: 'timeout', day: st.gameDay, text: 'Survived to the end' };
    else if (st.enslaved && R() < 0.01) st.end = { reason: 'stalled', day: st.gameDay, text: 'Rotting in chains' };
    if (st.end) st.phase = 'ended';
  }
  write();
  if (st.phase === 'ended') { setTimeout(() => process.exit(0), 3000); clearInterval(timer); }
}
const timer = setInterval(step, 1000);
step();

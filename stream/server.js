'use strict';
// Kenshi Bets: the stream's betting server.
//   node server.js           run the real show (launches Kenshi through scripts\)
//   node server.js --sim     run it against sim\fake-game.js, no Kenshi needed
// Overlay for OBS:  http://localhost:7777/overlay   (1920x1080 browser source)
// Host controls:    http://localhost:7777/admin     (this PC only)
// No npm packages: Node 22+ only.
const fs = require('fs');
const path = require('path');
const http = require('http');
const os = require('os');
const { readJson, fmtPts } = require('./lib/util');
const Ledger = require('./lib/ledger');
const { History } = require('./lib/history');
const { Planner } = require('./lib/planner');
const Book = require('./lib/book');
const Game = require('./lib/game');
const Show = require('./lib/show');
const Twitch = require('./lib/chat/twitch');
const Kick = require('./lib/chat/kick');
const YouTube = require('./lib/chat/youtube');

const ROOT = __dirname;
const argv = process.argv.slice(2);
const SIM = argv.indexOf('--sim') >= 0;
const cfgPath = (() => { const i = argv.indexOf('--config'); return i >= 0 ? argv[i + 1] : path.join(ROOT, 'config.json'); })();
const cfg = Object.assign(readJson(path.join(ROOT, 'config.example.json'), {}), readJson(cfgPath, {}));
cfg.sim = SIM;
if (SIM) {
  cfg.kenshiDir = path.join(os.tmpdir(), 'kenshibets-sim');
  if (argv.indexOf('--fast') >= 0) Object.assign(cfg, { betWindowSeconds: 12, resultsSeconds: 6, flashWindowSeconds: 4, maxRealMinutes: 0.6, simSpeed: 300, voteFirstAfterMinutes: 0.1, voteEveryMinutes: 0.15, voteWindowSeconds: 5 });
}
const dataDir = path.join(ROOT, SIM ? 'data-sim' : 'data');
fs.mkdirSync(dataDir, { recursive: true });
cfg.dataDir = dataDir;   // sim runs keep their files apart from the real show's

const logFile = path.join(dataDir, 'server.log');
function log(s) {
  const line = `[${new Date().toISOString().slice(11, 19)}] ${s}`;
  console.log(line);
  try { fs.appendFileSync(logFile, line + '\n'); } catch (e) {}
}

function loadStarts() {
  const own = path.join(ROOT, 'scripts', 'starts.json');
  const list = readJson(own, null) || readJson(path.join(ROOT, 'starts.default.json'), []);
  return list.filter(s => s && s.id && s.name);
}

const ledger = new Ledger(path.join(dataDir, 'ledger.json'), cfg);
const history = new History(path.join(dataDir, 'history.json'));
const planner = new Planner(cfg, history, loadStarts());
const book = new Book(cfg, ledger);
const game = new Game(cfg, ROOT, log);

const chats = [];
const say = text => { for (const c of chats) c.say(text); };
const show = new Show({ cfg, ledger, history, planner, book, game, say, log, root: ROOT });
show.root = ROOT;
if (SIM) show.history.root = dataDir;

// ---- chat commands ------------------------------------------------------------
const cooldown = {};
function reply(platform, text) { if (!text) return; const c = chats.find(x => x.platform === platform); if (c) c.say(text); }

function onMessage(msg) {
  const t = Date.now();
  const text = String(msg.text || '').trim();
  ledger.touch(msg.platform, msg.name, t);
  if (text[0] !== '!') return;
  const parts = text.slice(1).split(/\s+/);
  const cmd = parts.shift().toLowerCase();
  const k = ledger.key(msg.platform, msg.name);
  const u = ledger.get(k);
  // Light per-user cooldown on the read-only commands so chat isn't flooded.
  const spam = n => { const ck = k + cmd; if (cooldown[ck] && t - cooldown[ck] < n * 1000) return true; cooldown[ck] = t; return false; };
  switch (cmd) {
    case 'vote': case 'v':
      show.castVote(k, parts[0]);
      return;
    case 'bet': case 'b':
      return reply(msg.platform, book.bet(msg.platform, msg.name, parts, t));
    case 'points': case 'pts': case 'balance': case 'bal':
      if (spam(10)) return;
      return reply(msg.platform, `@${msg.name} ${fmtPts(u.points)} points (rank #${ledger.rank(k)}, ${u.wins}W/${u.losses}L)`);
    case 'mybets':
      if (spam(10)) return;
      return reply(msg.platform, book.myBets(msg.platform, msg.name));
    case 'odds': case 'markets': case 'bets':
      if (spam(20)) return;
      return reply(msg.platform, book.listOpen());
    case 'top': case 'leaderboard':
      if (spam(30)) return;
      return reply(msg.platform, 'Top: ' + ledger.top(5).map((x, i) => `${i + 1}. ${x.name} ${fmtPts(x.points)}`).join(' | '));
    case 'next': case 'queue':
      if (spam(20)) return;
      return reply(msg.platform, 'Up next: ' + planner.queue.map((q, i) => `${i + 1}. ${q.start.name} (${q.squadName}, ${q.personality})`).join(' | '));
    case 'records': case 'stats': {
      if (spam(30)) return;
      const r = history.records();
      return reply(msg.platform, `${r.runs} runs so far.` + (r.longest ? ` Longest: ${r.longest.squad} lasted ${r.longest.days} days (${r.longest.start}).` : '') +
                                 (r.richest ? ` Richest: ${r.richest.squad} with ${fmtPts(r.richest.cats)} cats.` : ''));
    }
    case 'help': case 'kb': case 'kenshibets': case 'commands':
      if (spam(30)) return;
      return reply(msg.platform, 'KENSHI BETS: free points, no real money. Bet on each run: !bet <#> <choice> <points> (e.g. !bet 1 over 200, "all" or "50%" work). ' +
                                 '!markets !mybets !points !top !next !records, and !vote when chat gets to pick the goal. Everyone starts with ' + cfg.startingPoints + ' and earns more just by chatting.');
    case 'kbskip': if (msg.mod) { log(`${msg.name} skipped the run`); show.skip(); } return;
    case 'kbpause': if (msg.mod) { show.paused = true; reply(msg.platform, 'Kenshi Bets will pause after this run.'); } return;
    case 'kbresume': if (msg.mod) { show.paused = false; reply(msg.platform, 'Kenshi Bets resumed.'); } return;
  }
}

if (!SIM || argv.indexOf('--chat') >= 0) {
  chats.push(new Twitch(cfg.twitch || {}, onMessage, log));
  chats.push(new Kick(cfg.kick || {}, onMessage, log));
  chats.push(new YouTube(cfg.youtube || {}, onMessage, log));
  for (const c of chats) c.start();
}

// ---- HTTP: overlay, state API, admin -------------------------------------------
const overlayDir = path.join(ROOT, 'overlay');
const MIME = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.css': 'text/css', '.png': 'image/png', '.svg': 'image/svg+xml', '.woff2': 'font/woff2' };
const isLocal = req => /^(::1|127\.0\.0\.1|::ffff:127\.0\.0\.1)$/.test(req.socket.remoteAddress);
function stateView() {
  const v = show.view();
  v.platforms = chats.map(c => c.status());
  v.startingPoints = cfg.startingPoints;
  return v;
}
const server = http.createServer((req, res) => {
  const url = new URL(req.url, 'http://x');
  const p = url.pathname;
  if (p === '/api/state') { res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' }); return res.end(JSON.stringify(stateView())); }
  if (p === '/api/admin' && req.method === 'POST') {
    if (!isLocal(req)) { res.writeHead(403); return res.end(); }
    const a = url.searchParams.get('a');
    if (a === 'skip') show.skip();
    if (a === 'pause') show.paused = true;
    if (a === 'resume') show.paused = false;
    if (a === 'reload-starts') planner.setStarts(loadStarts());
    if (a === 'client') { const c = url.searchParams.get('c'); if (c === 'meitou' || c === 're_kenshi') { cfg.client = c; log(`admin: client -> ${c} (from the next run)`); } }
    if (a === 'test-bet') onMessage({ platform: 'twitch', name: url.searchParams.get('name') || 'host', text: url.searchParams.get('text') || '', mod: true });
    log(`admin: ${a}`);
    res.writeHead(200, { 'Content-Type': 'application/json' });
    return res.end('{"ok":true}');
  }
  let file = p === '/' || p === '/overlay' ? 'index.html' : p === '/admin' ? 'admin.html' : p.replace(/^\/+/, '');
  file = path.join(overlayDir, path.normalize(file).replace(/^(\.\.[\/\\])+/, ''));
  if (!file.startsWith(overlayDir)) { res.writeHead(404); return res.end(); }
  fs.readFile(file, (err, buf) => {
    if (err) { res.writeHead(404); return res.end('not found'); }
    res.writeHead(200, { 'Content-Type': MIME[path.extname(file)] || 'application/octet-stream', 'Cache-Control': 'no-store' });
    res.end(buf);
  });
});
server.listen(cfg.port, () => log(`Kenshi Bets ${SIM ? '(SIM) ' : ''}on http://localhost:${cfg.port}/overlay  admin: /admin  starts: ${planner.starts.length}`));

setInterval(() => show.tick(), 1000);
setInterval(() => ledger.save(), 5000);
const bye = () => { ledger.save(); log('bye'); process.exit(0); };
process.on('SIGINT', bye);
process.on('SIGTERM', bye);

module.exports = { show, onMessage, cfg };

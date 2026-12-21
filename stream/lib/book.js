'use strict';
// The bet book for one run: its markets, viewers' bets, settling and refunds,
// and the chat commands that touch them.
const { Market } = require('./markets');
const { fmtPts } = require('./util');

class Book {
  constructor(cfg, ledger) {
    this.cfg = cfg;
    this.ledger = ledger;
    this.markets = [];
    this.nextId = 1;
    this.winners = {};     // userKey -> { name, platform, won, lost } for this run
  }

  reset() { this.markets = []; this.nextId = 1; this.winners = {}; }

  add(key, def, ctx, opts) {
    const m = new Market(this.nextId++, key, def, ctx, Object.assign({ houseSeed: this.cfg.houseSeed }, opts));
    this.markets.push(m);
    return m;
  }

  open() { return this.markets.filter(m => m.state === 'open'); }
  live() { return this.markets.filter(m => m.state === 'open' || m.state === 'locked'); }
  byId(id) { return this.markets.find(m => String(m.id) === String(id) || m.key === String(id).toLowerCase()); }

  lock(m) { if (m.state === 'open') m.state = 'locked'; }
  lockMain() { for (const m of this.markets) if (!m.flash) this.lock(m); }

  settle(m, opt) {
    if (m.state === 'settled' || m.state === 'void') return null;
    const pools = m.pools();
    const odds = pools[opt].odds;
    m.state = 'settled';
    m.result = opt;
    m.settledOdds = odds;
    let paid = 0, winners = 0;
    for (const k of Object.keys(m.bets)) {
      const b = m.bets[k];
      const u = this.ledger.get(k);
      if (!u) continue;
      const w = this.winners[k] || (this.winners[k] = { name: b.name, platform: u.platform, won: 0, lost: 0 });
      if (b.opt === opt) {
        const pay = Math.floor(b.amount * odds);
        u.points += pay;
        u.wins++;
        u.totalWon += pay - b.amount;
        if (pay - b.amount > u.biggestWin) u.biggestWin = pay - b.amount;
        w.won += pay - b.amount;
        paid += pay; winners++;
      } else {
        u.losses++;
        w.lost += b.amount;
      }
    }
    this.ledger.dirty = true;
    return { market: m, opt, odds, paid, winners, bettors: Object.keys(m.bets).length };
  }

  void(m, why) {
    if (m.state === 'settled' || m.state === 'void') return;
    for (const k of Object.keys(m.bets)) this.ledger.add(k, m.bets[k].amount);
    m.state = 'void';
    m.result = null;
    m.voidReason = why || '';
  }

  voidAll(why) { for (const m of this.markets) this.void(m, why); }

  topWinners(n) {
    return Object.keys(this.winners).map(k => this.winners[k])
      .map(w => ({ name: w.name, platform: w.platform, net: w.won - w.lost }))
      .sort((a, b) => b.net - a.net).slice(0, n);
  }

  // "!bet 2 yes 100", "!bet slave yes 100", "!bet over 100" (if only one open market has "over")
  bet(platform, name, args, t) {
    const u = this.ledger.touch(platform, name, t);
    const k = this.ledger.key(platform, name);
    const open = this.open();
    if (!open.length) return `@${name} no bets open right now. They open before every run.`;

    let m = null, optWord, amtWord;
    if (args.length >= 3) { m = this.byId(args[0]); optWord = args[1]; amtWord = args[2]; }
    if (!m || m.state !== 'open') {
      // No market named: find the one open market whose options include the word.
      optWord = args[0]; amtWord = args[1];
      const fits = open.filter(x => x.findOption(optWord));
      if (fits.length === 1) m = fits[0];
      else if (fits.length > 1) return `@${name} which bet? e.g. !bet ${fits[0].id} ${optWord} 100 (${fits.map(f => '#' + f.id).join(', ')})`;
      else if (args.length >= 3) return `@${name} bet #${args[0]} isn't open. Open: ${open.map(x => '#' + x.id).join(' ')}`;
      else return `@${name} try !bet <number> <choice> <points>, e.g. !bet 1 over 100. !markets lists them.`;
    }
    const opt = m.findOption(optWord);
    if (!opt) return `@${name} #${m.id} choices: ${m.options.map(o => o.key).join(' / ')}`;

    const existing = m.bets[k];
    const available = u.points + (existing ? existing.amount : 0);
    const raw = String(amtWord || '').toLowerCase().replace(/,/g, '');
    let amount;
    if (raw === 'all' || raw === 'max' || raw === 'allin') amount = available;
    else if (/^\d+%$/.test(raw)) amount = Math.floor(available * Math.min(100, parseInt(raw, 10)) / 100);
    else if (/^\d+(\.\d+)?k$/.test(raw)) amount = Math.floor(parseFloat(raw) * 1000);
    else if (/^\d+$/.test(raw)) amount = parseInt(raw, 10);
    else return `@${name} how much? e.g. !bet ${m.id} ${opt} 100 (you have ${fmtPts(available)})`;
    if (amount < this.cfg.minBet) return `@${name} smallest bet is ${this.cfg.minBet}.`;
    if (amount > available) return `@${name} you only have ${fmtPts(available)}.`;
    const cap = this.cfg.maxBet || 0;
    if (cap && amount > cap) amount = cap;

    u.points = available - amount;
    m.bets[k] = { opt, amount, name };
    this.ledger.dirty = true;
    return this.cfg.confirmBets ? `@${name} ${fmtPts(amount)} on #${m.id} ${opt.toUpperCase()}. ${fmtPts(u.points)} left.` : null;
  }

  myBets(platform, name) {
    const k = this.ledger.key(platform, name);
    const mine = this.live().filter(m => m.bets[k]).map(m => `#${m.id} ${m.bets[k].opt} ${fmtPts(m.bets[k].amount)}`);
    return mine.length ? `@${name} your bets: ${mine.join(', ')}` : `@${name} no bets this run.`;
  }

  listOpen() {
    const open = this.open();
    if (!open.length) return 'No bets open right now.';
    return open.map(m => {
      const p = m.pools();
      return `#${m.id} ${m.title} ` + m.options.map(o => `${o.key} x${p[o.key].odds}`).join(' / ');
    }).join(' | ');
  }
}

module.exports = Book;

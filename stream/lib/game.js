'use strict';
// Talks to Kenshi through files in <Kenshi>\kenshibets\:
//   run.json   (we write)  what the next run is
//   go.txt     (we write)  the runId, once bets are locked: the game unpauses
//   state.json (game)      telemetry, every 2 s
// Starting and stopping the game is done by PowerShell scripts in scripts\
// (kb-launch.ps1 / kb-kill.ps1), or by sim\fake-game.js in --sim mode.
const fs = require('fs');
const path = require('path');
const { execFile, spawn } = require('child_process');
const { readJson, writeJson } = require('./util');

class Game {
  constructor(cfg, root, log) {
    this.cfg = cfg;
    this.root = root;
    this.log = log;
    this.dir = path.join(cfg.kenshiDir, 'kenshibets');
    this.stateFile = path.join(this.dir, 'state.json');
    this.simProc = null;
  }

  ensureDir() { fs.mkdirSync(this.dir, { recursive: true }); }

  readState() { return readJson(this.stateFile, null); }

  clearState() {
    for (const f of ['state.json', 'go.txt']) { try { fs.unlinkSync(path.join(this.dir, f)); } catch (e) {} }
  }

  writeGo(runId) { this.ensureDir(); fs.writeFileSync(path.join(this.dir, 'go.txt'), String(runId)); }

  // Resolves to true when the game process started.
  launch(run) {
    this.ensureDir();
    this.clearState();
    const runFile = path.join(this.cfg.dataDir || path.join(this.root, 'data'), 'next-run.json');
    writeJson(runFile, run);
    writeJson(path.join(this.dir, 'run.json'), run);
    if (this.cfg.sim) return this.launchSim(run);
    return this.ps('kb-launch.ps1', ['-RunFile', runFile]);
  }

  kill() {
    if (this.cfg.sim) {
      if (this.simProc) { try { this.simProc.kill(); } catch (e) {} this.simProc = null; }
      return Promise.resolve(true);
    }
    return this.ps('kb-kill.ps1', []);
  }

  alive() {
    if (this.cfg.sim) return !!(this.simProc && this.simProc.exitCode === null);
    return true;   // the state.json heartbeat is the real check
  }

  ps(script, args) {
    const file = path.join(this.root, 'scripts', script);
    return new Promise(resolve => {
      execFile('powershell', ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', file].concat(args),
        { timeout: 120000, windowsHide: true }, (err, stdout, stderr) => {
          const out = (String(stdout || '') + String(stderr || '')).trim().split(/\r?\n/).slice(-4).join(' / ');
          if (err) { this.log(`${script} failed: ${err.message} ${out}`); resolve(false); }
          else { this.log(`${script}: ${out}`); resolve(true); }
        });
    });
  }

  launchSim(run) {
    const sim = path.join(this.root, 'sim', 'fake-game.js');
    this.simProc = spawn(process.execPath, [sim, this.dir, String(this.cfg.simSpeed || 60)], { stdio: 'inherit' });
    return Promise.resolve(true);
  }
}

module.exports = Game;

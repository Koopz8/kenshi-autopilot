// SelfTest.h - unattended in-game test, for the dev loop (tools/dev.ps1).
//
// Off unless <Kenshi>/autopilot_selftest.txt exists. Its first line names the
// save to load. The test loads it, drives the doctrine through every preset,
// reads each squad member's standing orders back from the game, and writes
// "SELFTEST ..." lines to RE_Kenshi_log.txt, ending with
// "SELFTEST DONE pass=N fail=M". The dev script then closes the game.

#pragma once

namespace SelfTest
{
    // Reads the trigger file. Call once from startPlugin().
    void Init();
    bool Active();

    // Per-frame driver, called from the GameWorld frame hook.
    void Frame();

    // Called by the periodicUpdate hook on every player-squad tick it sees,
    // so the test can confirm the tactical clock actually runs.
    void NoteTick();
}

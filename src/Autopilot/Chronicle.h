// Chronicle.h - the squad's story: notable events with the in-game day and
// hour, a running tally, and a text file you can read after a session
// (Kenshi\autopilot_chronicle.txt).

#pragma once

#include <string>

class ActivePlatoon;

namespace Chronicle
{
    enum Kind
    {
        FIGHT_WON, FIGHT_LOST, DEATH, RECRUIT, CAPTURE, BOUNTY, SLAVE_SOLD,
        LOOT, TRADE, TOWN_FOUND, ARRIVED, SPLIT, OTHER, TOWN_TAKEN, ENSLAVED, ESCAPED, KIND_COUNT
    };

    void Record(Kind k, const std::string& text, int cats = 0);
    void Tick(ActivePlatoon* squad);        // notices deaths
    std::string Recent(int lines);          // newest first
    std::string Tally();                    // one line: "Day 3: 4 fights won, ..."
    int  Count(Kind k);
    int  Cats();                            // cats earned via the chronicle's events
    void StartSession(const std::string& label);
    void KeepFile(bool on);                 // off for self-test runs
    double GameHours();                     // in-game hours since the start
    typedef void (*Listener)(int kind, const std::string& text);
    void SetListener(Listener f);           // told about every Record (Kenshi Bets)
}

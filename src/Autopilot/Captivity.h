// Captivity.h - when the squad gets captured: notice it, wait and get
// stronger, pick the moment, escape, and break other prisoners out.

#pragma once

#include <string>

class Character;

namespace Captivity
{
    bool        Captive(Character* c);           // shackled, caged or owned as a slave
    std::string Describe(Character* c);          // one line for logs and narration
    float       EscapeChance(Character* c);      // 0..1, the game's own estimate

    // Runs over the squad's members (all of them, including captives).
    void Tick(Character** members, int n);
    std::string Status();                        // "" or e.g. "2 enslaved; Eon is working at the shackles"
    bool Busy();                                 // someone is enslaved or on the run

    // Probe helpers (survey mode).
    bool Chain(Character* c, Character* owner);
    void TryEscape(Character* c, int variant);   // which order frees someone is being probed
    const char* VariantName(int variant);
}

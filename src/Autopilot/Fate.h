// Fate.h - every run plays out differently.
//
// When the autopilot is engaged, Fate rolls a run: a seed, a crew name, a
// personality (doctrine traits pulled around a random archetype) and a
// starting goal. While it runs, the squad's mood shifts with what happens to
// it (beaten up -> train, broke -> get rich, flush -> conquer) and with plain
// whims, more often the higher the Improvisation trait. Factions that beat
// the squad become rivals, and grudges send it after them.
//
// The run is also written to Kenshi\autopilot_run.txt (seed, crew, goal,
// mood, rival) so other tools, like a stream overlay, can read it.

#pragma once

#include <string>

class Character;
class Faction;

namespace Fate
{
    void NewRun(unsigned seed = 0);      // 0 = pick one from the clock
    void Tick();                         // call from the tactical clock
    unsigned    Seed();
    std::string Crew();                  // e.g. "The Rusty Vultures"
    std::string Mood();                  // e.g. "Bloodthirsty" (or "")
    std::string Status();                // one line for the panel
    std::string Rival();                 // rival faction name, or ""

    // Called by other modules.
    void LostTo(Faction* enemy);         // a fight went badly against them
    bool IsRival(Character* c);

    // Deterministic dice for the whole run (seeded).
    float Roll();                        // 0..1
}

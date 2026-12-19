// Brain.h - the squad's reflexes (roadmap v2: the interrupt layer).
//
// Posture (Doctrine.h) decides HOW the squad fights. The brain decides WHEN to
// stop fighting: pull out when the fight turns, go back for the fallen, patch
// people up once it's quiet. Every decision is narrated, because the point of
// the mod is a run you enjoy watching.
//
// Split in two on purpose:
//   - Decide() is pure: a snapshot of the squad + the traits in, one decision
//     out. No game calls, so the self-test can feed it made-up squads.
//   - Tick() senses the real squad, calls Decide(), and issues the orders.

#pragma once

#include "Doctrine.h"
#include <string>

class ActivePlatoon;
class Character;

namespace Brain
{
    const int MAX_MEMBERS = 32;

    struct MemberView
    {
        bool  down;        // KO'd or otherwise unable to act (not dead)
        bool  dead;
        bool  inCombat;
        bool  carried;     // someone is already carrying them
        float blood01;     // blood / max blood, 0..1
        bool  bleeding;
        bool  treatedRecently;   // someone was sent to them in the last 30 s
        MemberView() : down(false), dead(false), inCombat(false), carried(false),
                       blood01(1.0f), bleeding(false), treatedRecently(false) {}
    };

    struct SquadView
    {
        int        n;
        MemberView m[MAX_MEMBERS];
        SquadView() : n(0) {}
    };

    enum Action
    {
        ACT_NONE,
        ACT_RETREAT,      // everyone standing pulls back; a loyal squad carries the fallen
        ACT_RESCUE,       // mid-fight: someone breaks off to first-aid a downed friend
        ACT_PATCH_UP,     // fight's over: treat the worst-off member
    };

    struct Decision
    {
        Action act;
        int    actor;     // squad index, -1 for "everyone standing"
        int    subject;   // squad index of the person helped/carried, -1 if none
        Decision() : act(ACT_NONE), actor(-1), subject(-1) {}
    };

    // The trait -> threshold mapping, exposed so the panel can show it.
    // Fraction of the squad that must be down before it pulls out.
    float RetreatThreshold(const Doctrine::Traits& t);

    Decision Decide(const SquadView& v, const Doctrine::Traits& t);

    // Sense -> decide -> issue. Call from the tactical clock (2 Hz).
    void Tick(ActivePlatoon* squad);

    // What it's thinking, for the panel: the latest few narrated lines,
    // newest first, joined with newlines.
    std::string Thoughts();

    // True while the reflexes have the squad: fighting, someone down,
    // committed to a retreat, or an order issued in the last few seconds.
    // Journey waits while this is set.
    bool Busy();
    bool Retreating();            // pulling out of a lost fight

    // Add a line to the narration box (Journey uses this too).
    void Narrate(const std::string& line);

    // For the self-test.
    const Decision& LastIssued();
    unsigned        IssuedCount();
    void            ForceRetreat(ActivePlatoon* squad);   // issue a retreat now
    int             UnitTests(std::string& report);       // returns failures
}

// Doctrine.h — the autopilot's control surface.
//
// Traits are continuous [0,1] dials the player sets. They reach the game through
// three layers (see design doc §7.1); this header covers the third and simplest:
// POSTURE, the mapping onto Kenshi's own standing orders. Posture needs no planner
// and no probe results, so it ships first.

#pragma once

#include <kenshi/Enums.h>
#include <string>

class Character;
class ActivePlatoon;

namespace Doctrine
{
    // -----------------------------------------------------------------------
    // Traits — what the player actually manipulates.
    // -----------------------------------------------------------------------
    struct Traits
    {
        float aggression;    // picks fights, chases, taunts
        float caution;       // disengages early, keeps distance, blocks
        float greed;         // loots and trades over everything else
        float curiosity;     // pushes into unexplored zones
        float loyalty;       // how far it will go for a downed member

        // Not a personality trait: how deterministic the run is.
        // 0 => FitnessSelector::chooseHighest(), 1 => chooseAnItem().
        float improvisation;

        Traits()
            : aggression(0.5f), caution(0.5f), greed(0.5f)
            , curiosity(0.5f), loyalty(0.7f), improvisation(0.4f) {}

        bool operator==(const Traits& o) const;
        bool operator!=(const Traits& o) const { return !(*this == o); }
    };

    enum Preset { PRESET_CAREFUL, PRESET_BALANCED, PRESET_RECKLESS,
                  PRESET_MERCHANT, PRESET_ZEALOT,   PRESET_SCAVENGER,
                  PRESET_COUNT };

    Traits      GetPreset(Preset p);
    const char* GetPresetName(Preset p);

    // -----------------------------------------------------------------------
    // Posture — the derived standing-order state.
    //
    // MessageForB::StandingOrder splits at the M__TOGGLEORDERS__AFTER__THIS_
    // marker. Before it, the values are mutually-exclusive SELECTIONS within a
    // group (speed: RUN/JOG/WALK; stance: AGG/DEF; range: FAR/NEAR; stealth:
    // ON/OFF) and are applied by setting the one you want. After it, they are
    // independent BOOLEAN TOGGLES, and getStandingOrder() reads them back.
    //
    // That split is why this struct stores selections as values and toggles as
    // bools: they are applied and diffed differently.
    // -----------------------------------------------------------------------
    struct Posture
    {
        // selections (pre-marker)
        MessageForB::StandingOrder speed;    // RUN / JOG / WALK
        MessageForB::StandingOrder stance;   // AGG / DEF
        MessageForB::StandingOrder range;    // FAR / NEAR
        bool stealth;                        // -> STEALTH_ON / STEALTH_OFF

        // toggles (post-marker)
        bool block;      // M_SET_ORDER_DEFENSIVE_COMBAT
        bool hold;       // M_SET_ORDER_HOLD
        bool passive;    // M_SET_ORDER_PASSIVE
        bool taunt;      // M_SET_ORDER_TAUNT
        bool chase;      // M_SET_ORDER_CHASE

        bool operator==(const Posture& o) const;
        bool operator!=(const Posture& o) const { return !(*this == o); }

        std::string describe() const;   // for the legibility panel + run log
    };

    // Pure function: traits in, posture out. No game state touched, so it is
    // trivially testable and the panel can preview it before committing.
    Posture DerivePosture(const Traits& t);

    // -----------------------------------------------------------------------
    // Application
    // -----------------------------------------------------------------------

    // Applies posture to one character. Idempotent: toggles are diffed against
    // getStandingOrder() and selections against the cached last-applied value,
    // so calling this every tactical tick costs almost nothing.
    void ApplyPosture(Character* c, const Posture& p);

    // Applies to every member of a player squad, including unselected ones
    // (design doc §5 — selection is a UI filter, not a gate). Deliberately does
    // NOT use PlayerInterface::setOrderSelectedCharacters, which would only
    // reach the selection and would also clobber the player's own selection UX.
    void ApplyPostureToSquad(ActivePlatoon* squad, const Posture& p);

    // -----------------------------------------------------------------------
    // Live state
    // -----------------------------------------------------------------------
    const Traits&  Current();
    const Posture& CurrentPosture();
    void           SetTraits(const Traits& t);   // recomputes posture, marks dirty
    bool           ConsumeDirty();               // true once after any change
    void           ForgetCharacter(Character* c);// drop cached posture on death/leave
}

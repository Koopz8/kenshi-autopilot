#include "Doctrine.h"

#include <Debug.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>

#include <map>
#include <sstream>
#include <cmath>

namespace Doctrine
{
namespace
{
    Traits  g_traits;
    // Derived from the default traits up front. Without this, the startup call
    // SetTraits(Balanced) matches the default traits, returns early, and the
    // squad gets a zeroed posture (speed/stance/range enum 0) until the first
    // slider move.
    Posture g_posture = DerivePosture(g_traits);
    bool    g_dirty = true;

    // Last posture we successfully applied, per character. Selections have no
    // getter, so they must be cached; toggles are diffed against the game.
    std::map<Character*, Posture> g_applied;

    inline bool feq(float a, float b) { return std::fabs(a - b) < 0.001f; }

    // Pre-marker values are exclusive selections: assert the one you want.
    inline void Select(Character* c, MessageForB::StandingOrder o)
    {
        c->setStandingOrder(o, true);
    }

    // Post-marker values are booleans: only write when the game disagrees.
    inline void Toggle(Character* c, MessageForB::StandingOrder o, bool want)
    {
        if (c->getStandingOrder(o) != want)
            c->setStandingOrder(o, want);
    }
}

// ---------------------------------------------------------------------------
// Traits
// ---------------------------------------------------------------------------

bool Traits::operator==(const Traits& o) const
{
    return feq(aggression, o.aggression) && feq(caution,  o.caution)
        && feq(greed,      o.greed)      && feq(curiosity,o.curiosity)
        && feq(loyalty,    o.loyalty)    && feq(improvisation, o.improvisation);
}

Traits GetPreset(Preset p)
{
    Traits t;
    switch (p)
    {
    //                          aggr  caut  greed  curio loyal improv
    case PRESET_CAREFUL:   t = Traits(); t.aggression=0.20f; t.caution=0.85f;
                           t.greed=0.40f; t.curiosity=0.30f; t.loyalty=0.90f;
                           t.improvisation=0.25f; break;
    case PRESET_RECKLESS:  t.aggression=0.90f; t.caution=0.15f; t.greed=0.50f;
                           t.curiosity=0.75f; t.loyalty=0.50f;
                           t.improvisation=0.65f; break;
    case PRESET_MERCHANT:  t.aggression=0.20f; t.caution=0.70f; t.greed=0.95f;
                           t.curiosity=0.55f; t.loyalty=0.70f;
                           t.improvisation=0.30f; break;
    case PRESET_ZEALOT:    t.aggression=0.85f; t.caution=0.30f; t.greed=0.10f;
                           t.curiosity=0.35f; t.loyalty=1.00f;
                           t.improvisation=0.35f; break;
    case PRESET_SCAVENGER: t.aggression=0.35f; t.caution=0.75f; t.greed=0.85f;
                           t.curiosity=0.80f; t.loyalty=0.45f;
                           t.improvisation=0.55f; break;
    case PRESET_BALANCED:
    default:               break;   // constructor defaults
    }
    return t;
}

const char* GetPresetName(Preset p)
{
    static const char* names[PRESET_COUNT] =
        { "Careful", "Balanced", "Reckless", "Merchant", "Zealot", "Scavenger" };
    return (p >= 0 && p < PRESET_COUNT) ? names[p] : "?";
}

// ---------------------------------------------------------------------------
// Posture derivation — the whole trait→behaviour mapping, in one pure function
// ---------------------------------------------------------------------------

bool Posture::operator==(const Posture& o) const
{
    return speed == o.speed && stance == o.stance && range == o.range
        && stealth == o.stealth && block == o.block && hold == o.hold
        && passive == o.passive && taunt == o.taunt && chase == o.chase;
}

Posture DerivePosture(const Traits& t)
{
    Posture p;

    // Stance is a contest, not a threshold — it is the relative weight of the
    // two combat traits that decides whether this squad steps forward or back.
    p.stance = (t.aggression >= t.caution) ? MessageForB::M_SET_ORDER_AGG
                                           : MessageForB::M_SET_ORDER_DEF;

    // Urgency drives movement speed: either wanting to get somewhere new, or
    // wanting to not be here.
    const float urgency = (t.curiosity > t.caution) ? t.curiosity : t.caution;
    p.speed = (urgency > 0.66f) ? MessageForB::M_SET_ORDER_RUN
            : (urgency > 0.33f) ? MessageForB::M_SET_ORDER_JOG
                                : MessageForB::M_SET_ORDER_WALK;

    p.range   = (t.caution > 0.55f) ? MessageForB::M_SET_ORDER_FAR
                                    : MessageForB::M_SET_ORDER_NEAR;

    // Sneaking is cautious *and* unaggressive — a careful brawler still walks in.
    p.stealth = (t.caution > 0.75f && t.aggression < 0.35f);

    p.block   = (t.caution    > 0.45f);
    p.hold    = (t.caution    > 0.90f);   // near-total turtling
    p.passive = (t.aggression < 0.15f);
    p.taunt   = (t.aggression > 0.75f);
    p.chase   = (t.aggression > 0.60f);

    // A passive squad that also chases is incoherent; aggression wins the tie
    // because passive is the more extreme claim.
    if (p.passive) { p.chase = false; p.taunt = false; }

    return p;
}

std::string Posture::describe() const
{
    std::ostringstream o;
    o << (stance == MessageForB::M_SET_ORDER_AGG ? "aggressive" : "defensive")
      << ", " << (speed == MessageForB::M_SET_ORDER_RUN  ? "running"
                : speed == MessageForB::M_SET_ORDER_JOG  ? "jogging" : "walking")
      << ", keeping " << (range == MessageForB::M_SET_ORDER_FAR ? "distance" : "close");
    if (stealth) o << ", sneaking";
    if (block)   o << ", blocking";
    if (hold)    o << ", holding position";
    if (passive) o << ", passive";
    if (taunt)   o << ", taunting";
    if (chase)   o << ", chasing";
    return o.str();
}

// ---------------------------------------------------------------------------
// Application
// ---------------------------------------------------------------------------

void ApplyPosture(Character* c, const Posture& p)
{
    if (!c) return;

    std::map<Character*, Posture>::iterator it = g_applied.find(c);
    const bool known = (it != g_applied.end());

    // Selections have no getter — only re-assert when our cache says otherwise,
    // or when we have never seen this character before.
    if (!known || it->second.speed != p.speed)     Select(c, p.speed);
    if (!known || it->second.stance != p.stance)   Select(c, p.stance);
    if (!known || it->second.range != p.range)     Select(c, p.range);
    if (!known || it->second.stealth != p.stealth)
        Select(c, p.stealth ? MessageForB::M_SET_ORDER_STEALTH_ON
                            : MessageForB::M_SET_ORDER_STEALTH_OFF);

    // Toggles are readable, so diff against the game itself. This also repairs
    // drift if the player flips something by hand.
    Toggle(c, MessageForB::M_SET_ORDER_DEFENSIVE_COMBAT, p.block);
    Toggle(c, MessageForB::M_SET_ORDER_HOLD,             p.hold);
    Toggle(c, MessageForB::M_SET_ORDER_PASSIVE,          p.passive);
    Toggle(c, MessageForB::M_SET_ORDER_TAUNT,            p.taunt);
    Toggle(c, MessageForB::M_SET_ORDER_CHASE,            p.chase);

    g_applied[c] = p;
}

void ApplyPostureToSquad(ActivePlatoon* squad, const Posture& p)
{
    if (!squad || !squad->isPlayer) return;

    lektor<RootObject*>* things = squad->getThings();
    if (!things) return;

    for (int i = 0; i < (int)things->size(); ++i)
    {
        // The engine's own type tag, not dynamic_cast: the plugin's RTTI for
        // Character is not the game's, so dynamic_cast across the boundary is
        // not something to rely on.
        RootObject* o = (*things)[i];
        if (!o || o->getDataType() != CHARACTER) continue;
        Character* c = static_cast<Character*>(o);

        // Downed, imprisoned or shackled characters cannot take orders; skip
        // them rather than burning calls, and drop the cache so posture is
        // re-applied in full when they come back.
        if (!c->canTakePlayerOrdersAtThisTime()) { ForgetCharacter(c); continue; }

        ApplyPosture(c, p);
    }
}

// ---------------------------------------------------------------------------
// Live state
// ---------------------------------------------------------------------------

const Traits&  Current()        { return g_traits;  }
const Posture& CurrentPosture() { return g_posture; }

void SetTraits(const Traits& t)
{
    if (t == g_traits) return;

    g_traits = t;
    const Posture next = DerivePosture(t);

    if (next != g_posture)
    {
        g_posture = next;
        g_applied.clear();          // force a full re-apply on the next tick
        DebugLog("doctrine: posture -> " + g_posture.describe());
    }
    g_dirty = true;
}

bool ConsumeDirty()          { bool d = g_dirty; g_dirty = false; return d; }
void ForgetCharacter(Character* c) { g_applied.erase(c); }

} // namespace Doctrine

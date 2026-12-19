// Captives.cpp - see Captives.h. VC++ 2010.

#include "Chronicle.h"
#include "Captives.h"
#include "Activities.h"
#include "World.h"
#include "Doctrine.h"
#include "Money.h"

#include <Debug.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>
#include <kenshi/BountyManager.h>
#include <kenshi/CharStats.h>
#include <kenshi/MedicalSystem.h>
#include "Journey.h"
#include <ogre/OgreVector3.h>

#include <set>
#include <cstdio>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace Brain { void Narrate(const std::string& line); }

namespace Captives
{
namespace
{
    Character* g_captive = NULL;
    Character* g_carrier = NULL;
    bool       g_lifted = false;
    DWORD      g_started = 0, g_lastOrder = 0, g_lastScan = 0;
    const DWORD PICKUP_MS = 30000;
    const float RADIUS = 900.0f;
    std::set<Character*> g_skip;           // couldn't pick up / already sold: leave alone
    std::set<Character*> g_noBuyerSaid;    // "nobody here buys" said once per captive per town
    void*      g_noBuyerTown = NULL;
    Offer      g_offer;                    // the buyer we're walking to
    bool       g_selling = false;
    DWORD      g_sellStarted = 0, g_sellOrder = 0, g_lastLook = 0;
    std::string g_report;
    const DWORD SELL_MS = 90000;
    const float HANDOVER = 150.0f;

    bool Contains(const std::string& hay, const char* needle)
    {
        std::string h = hay, n = needle;
        for (size_t i = 0; i < h.size(); ++i) h[i] = (char)tolower((unsigned char)h[i]);
        for (size_t i = 0; i < n.size(); ++i) n[i] = (char)tolower((unsigned char)n[i]);
        return h.find(n) != std::string::npos;
    }

    bool Free(Character* c)
    {
        return c && !c->isDead() && !c->isDown() && !c->isBeingCarried() && !c->isCarryingSomething
            && !c->isInCombatMode(true, true);
    }

    void Lift()
    {
        g_carrier->addOrder(NULL, LIFT_PERSON_PLAYER_ORDER, g_captive, false, true, g_captive->getPosition());
        g_lastOrder = GetTickCount();
    }

    void Drop(const char* why)
    {
        if (why && g_captive) DebugLog(std::string("captives: dropped job on ") + g_captive->getName() + ": " + why);
        if (g_captive && !g_lifted) g_skip.insert(g_captive);
        g_captive = g_carrier = NULL; g_lifted = false;
    }
}

int Bounty(Character* c) { return c ? c->crimes.getTotalBounty() : 0; }

int SlavePrice(Character* c)
{
    CharStats* st = c ? c->getStats() : NULL;
    const float skill = st ? st->getOverallSkillLevel_0_100() : 10.0f;
    return 400 + (int)(40.0f * skill);
}

bool FindBuyer(Character* captive, const Ogre::Vector3& around, Offer& out, std::string* report)
{
    out.buyer = NULL; out.price = 0; out.bounty = false;
    if (!captive) return false;
    Character* near_[160];
    const int n = World::CharactersNear(around, 3000.0f, near_, 160);
    Character* police = NULL; int policeB = 0; float policeD = 1e9f;
    Character* slaver = NULL; float slaverD = 1e9f;
    int looked = 0;
    std::set<Faction*> seen;
    for (int i = 0; i < n; ++i)
    {
        Character* c = near_[i];
        if (!c || c == captive || c->isPlayerCharacter() || c->isDead() || c->isDown()) continue;
        if (World::HostileToPlayer(c)) continue;
        ++looked;
        Faction* f = c->getFaction();
        const float d = c->getPosition().distance(around);
        // Police: someone from a faction that holds a bounty on the captive.
        // getActualBounty answered 10,000c to a Free Trader in Squin, so only
        // law-enforcement factions (the town guard) take bounties.
        const int b = World::IsLawFaction(f) ? captive->crimes.getActualBounty(f) : 0;
        if (b > 0 && (b > policeB || (b == policeB && d < policeD))) { police = c; policeB = b; policeD = d; }
        // Slavers: by faction name or by their own name.
        const std::string fn = World::FactionName(f);
        if ((Contains(fn, "slave") || Contains(c->getName(), "slaver") || Contains(c->getName(), "slave trader")) && d < slaverD)
        { slaver = c; slaverD = d; }
        if (report && seen.insert(f).second && seen.size() <= 8)
            *report += "  faction '" + fn + "'" + (World::IsLawFaction(f) ? " [law]" : "") + "\n";
    }
    if (report)
    {
        char b[160];
        sprintf_s(b, sizeof(b), "  %d friendly people within 3000; police buyer %s (%dc), slaver %s\n", looked,
                  police ? police->getName().c_str() : "-", policeB, slaver ? slaver->getName().c_str() : "-");
        *report += b;
    }
    if (police) { out.buyer = police; out.price = policeB; out.bounty = true; out.where = World::FactionName(police->getFaction()); return true; }
    if (slaver) { out.buyer = slaver; out.price = SlavePrice(captive); out.bounty = false; out.where = World::FactionName(slaver->getFaction()); return true; }
    return false;
}

int Sell(const Offer& o)
{
    if (!g_lifted || !g_captive || !g_carrier || !o.buyer) return 0;
    Character* captive = g_captive;
    if (o.bounty) captive->crimes.notifyPlayerClaimBounty(o.buyer->getFaction());
    Money::Add(o.price);
    // Keep them out cold at the buyer's feet; the town deals with them.
    MedicalSystem* med = captive->getMedical();
    if (med) med->knockoutForceTimer(180.0f);
    g_carrier->addOrder(NULL, PUT_DOWN_OBJECT, captive, false, true, o.buyer->getPosition());
    Brain::Narrate(g_carrier->getName() + (o.bounty ? " turns in " : " sells ") + captive->getName()
                   + " to " + o.buyer->getName() + " for " + Money::Fmt(o.price)
                   + (o.bounty ? " bounty" : "") + " (" + Money::Fmt(Money::Get()) + " total)");
    Chronicle::Record(o.bounty ? Chronicle::BOUNTY : Chronicle::SLAVE_SOLD,
                      g_carrier->getName() + (o.bounty ? " claimed the bounty on " : " sold ") + captive->getName()
                      + " to " + o.buyer->getName() + " for " + Money::Fmt(o.price), o.price);
    g_skip.insert(captive);
    g_captive = g_carrier = NULL; g_lifted = false; g_selling = false;
    return o.price;
}

std::string Report() { return g_report; }
Character* Captive() { return g_lifted ? g_captive : NULL; }
Character* Carrier() { return g_lifted ? g_carrier : NULL; }
bool Busy() { return g_captive && !g_lifted; }

Character* Capture(ActivePlatoon* squad, Character* c)
{
    if (!squad || !c) return NULL;
    Character* best = NULL; float bestD = 1e9f;
    lektor<RootObject*>* things = squad->getThings();
    for (int i = 0; things && i < (int)things->size(); ++i)
    {
        RootObject* o = (*things)[i];
        if (!o || o->getDataType() != CHARACTER) continue;
        Character* m = static_cast<Character*>(o);
        if (m->isDead() || m->isDown() || m->isBeingCarried() || m->isCarryingSomething) continue;
        // Prefer someone out of combat; a squad still in combat stance after a
        // fight (seen in Squin) can still send a fighter.
        const float d = m->getPosition().distance(c->getPosition()) + (Free(m) ? 0.0f : 5000.0f);
        if (d < bestD) { bestD = d; best = m; }
    }
    if (!best) return NULL;
    g_captive = c; g_carrier = best; g_lifted = false; g_started = GetTickCount();
    Lift();
    const int b = Bounty(c);
    Brain::Narrate(best->getName() + " goes to tie up " + c->getName()
                   + (b > 0 ? std::string(" (") + Money::Fmt(b) + " bounty)" : std::string(" to sell")));
    return best;
}

void Tick(ActivePlatoon* squad, bool busy)
{
    const DWORD now = GetTickCount();

    if (g_captive)
    {
        if (g_captive->isDead()) { if (g_lifted) Brain::Narrate(g_captive->getName() + " didn't make it"); Drop("captive died"); return; }
        if (!g_lifted)
        {
            if (g_carrier->isCarryingSomething && g_captive->isBeingCarried())
            {
                g_lifted = true;
                Brain::Narrate(g_carrier->getName() + " hoists " + g_captive->getName() + " over a shoulder");
                Chronicle::Record(Chronicle::CAPTURE, g_carrier->getName() + " took " + g_captive->getName() + " captive");
            }
            else if (!g_captive->isDown() && now - g_started > 3000) Drop("woke up");
            else if (g_carrier->isDead() || g_carrier->isDown() || now - g_started > PICKUP_MS) Drop("timed out");
            else if (now - g_lastOrder > 6000) Lift();
        }
        else if (g_selling)
        {
            if (!g_offer.buyer || g_offer.buyer->isDead() || g_carrier->isDown() || now - g_sellStarted > SELL_MS)
            { g_selling = false; g_report = "gave up on the sale"; }
            else if (g_carrier->getPosition().distance(g_offer.buyer->getPosition()) <= HANDOVER) Sell(g_offer);
            else if (now - g_sellOrder > 6000)
            {
                g_carrier->addOrder(NULL, MOVE_CUS_ORDERED, NULL, false, true, g_offer.buyer->getPosition());
                g_sellOrder = now;
            }
            if (g_selling) Journey::ExtendRest(20000);
            return;
        }
        else if (!g_captive->isBeingCarried() || !g_carrier->isCarryingSomething)
        {
            // Put down (by the game, a fight, or the player). Pick back up if still out.
            if (g_captive->isDown() && Free(g_carrier)) { g_lifted = false; g_started = now; Lift(); }
            else Drop("no longer carried");
        }
        else if (Journey::RestingIn() && !busy && now - g_lastLook > 5000)
        {
            // In town with a captive: look for someone to sell them to.
            g_lastLook = now;
            void* town = Journey::RestingIn();
            if (town != g_noBuyerTown) { g_noBuyerSaid.clear(); g_noBuyerTown = town; }
            if (FindBuyer(g_captive, g_carrier->getPosition(), g_offer, NULL))
            {
                g_selling = true; g_sellStarted = now; g_sellOrder = 0;
                Brain::Narrate(g_carrier->getName() + " carries " + g_captive->getName() + " over to "
                               + g_offer.buyer->getName() + (g_offer.bounty ? " to claim the bounty" : " to sell"));
                Journey::ExtendRest(30000);
            }
            else if (!g_noBuyerSaid.count(g_captive))
            {
                g_noBuyerSaid.insert(g_captive);
                Brain::Narrate("Nobody here wants " + g_captive->getName() + ". Keeping them for the next town");
            }
        }
        return;
    }

    if (!Activities::On(Activities::SLAVING) || !squad || busy) return;
    if (now - g_lastScan < 3000) return;
    g_lastScan = now;

    // Centre of the squad.
    Ogre::Vector3 centre(0, 0, 0); int n = 0;
    lektor<RootObject*>* things = squad->getThings();
    for (int i = 0; things && i < (int)things->size(); ++i)
    {
        RootObject* o = (*things)[i];
        if (o && o->getDataType() == CHARACTER) { centre += static_cast<Character*>(o)->getPosition(); ++n; }
    }
    if (!n) return;
    centre /= (float)n;

    Character* around[128];
    const int k = World::CharactersNear(centre, RADIUS, around, 128);
    Character* pick = NULL; int pickB = -1; float pickD = 1e9f;
    for (int i = 0; i < k; ++i)
    {
        Character* c = around[i];
        if (!c || c->isPlayerCharacter() || c->isDead() || !c->isDown() || c->isBeingCarried()) continue;
        const int b = Bounty(c);
        // Bounty hunting knocks out people who aren't at war with us too.
        if (g_skip.count(c) || (!World::HostileToPlayer(c) && b <= 0)) continue;
        const float d = c->getPosition().distance(centre);
        if (b > pickB || (b == pickB && d < pickD)) { pick = c; pickB = b; pickD = d; }
    }
    if (!pick) return;
    // Slaving for profit needs some greed; a bounty is worth it to anyone.
    if (pickB <= 0 && Doctrine::Current().greed < 0.35f) return;
    Capture(squad, pick);
}
}

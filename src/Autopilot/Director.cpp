// Director.cpp - see Director.h. VC++ 2010.

#define BOOST_ALL_NO_LIB
#define BOOST_ERROR_CODE_HEADER_ONLY
#define BOOST_SYSTEM_NO_DEPRECATED
#include "Director.h"
#include "Activities.h"

#include <Debug.h>
#include <kenshi/Globals.h>
#include <kenshi/GameWorld.h>
#include <kenshi/PlayerInterface.h>
#include <kenshi/CameraClass.h>
#include <kenshi/Character.h>
#include <kenshi/Platoon.h>
#include <kenshi/RootObject.h>
#include <kenshi/util/hand.h>

#include <Windows.h>

namespace Director
{
namespace
{
    enum Prio { P_NONE, P_WALK, P_CARRY, P_FIGHT };
    const char* kWhy[] = { "", "leading the way", "carrying someone", "fighting" };

    Character* g_focus = NULL;
    int g_prio = P_NONE;
    DWORD g_since = 0;
    DWORD g_backOffUntil = 0;
    bool g_following = false;
    const DWORD HOLD_MS = 8000;
    const DWORD BACK_OFF_MS = 30000;

    CameraClass* Cam() { return (ou && ou->player) ? ou->player->getCamera() : NULL; }

    int PrioOf(Character* c)
    {
        if (!c || c->isDead() || c->isDown() || c->isBeingCarried()) return P_NONE;
        if (c->isInCombatMode(true, true)) return P_FIGHT;
        if (c->isCarryingSomething) return P_CARRY;
        return P_WALK;
    }

    Character* Best(ActivePlatoon* squad, int* prioOut)
    {
        Character* best = NULL; int bp = P_NONE;
        lektor<RootObject*>* things = squad ? squad->getThings() : NULL;
        for (int i = 0; things && i < (int)things->size(); ++i)
        {
            RootObject* o = (*things)[i];
            if (!o || o->getDataType() != CHARACTER) continue;
            Character* c = static_cast<Character*>(o);
            const int p = PrioOf(c);
            if (p > bp) { bp = p; best = c; }
        }
        *prioOut = bp;
        return best;
    }
}

void Stop()
{
    CameraClass* cam = Cam();
    if (g_following && cam) cam->stopFollowing();
    g_following = false; g_focus = NULL; g_prio = P_NONE;
}

Character* Focus() { return g_following ? g_focus : NULL; }

std::string Shot()
{
    if (!g_following || !g_focus) return "";
    return "Camera on " + g_focus->getName() + " (" + kWhy[g_prio] + ")";
}

void Tick(ActivePlatoon* squad)
{
    if (!Activities::On(Activities::CAMERA)) { if (g_following) Stop(); return; }
    CameraClass* cam = Cam();
    if (!cam || !squad) return;
    const DWORD now = GetTickCount();
    if (now < g_backOffUntil) return;

    // The player moved the camera or followed someone else: leave it with them.
    Character* followed = cam->getFollowObject().getCharacter();
    if (g_following && g_focus && followed != g_focus)
    {
        DebugLog("director: player took the camera, backing off (now following "
                 + std::string(followed ? followed->getName() : std::string("nobody")) + ")");
        g_following = false; g_focus = NULL; g_prio = P_NONE;
        g_backOffUntil = now + BACK_OFF_MS;
        return;
    }

    int bp = P_NONE;
    Character* best = Best(squad, &bp);
    if (!best) return;
    const int cur = PrioOf(g_focus);
    if (g_following && cur != P_NONE)
    {
        // Fight flags flicker, so a shot is held a while before anyone else
        // gets the camera, and only someone more interesting takes it.
        if (best == g_focus || bp <= cur || now - g_since < HOLD_MS) { g_prio = cur; return; }
    }

    cam->followObject(hand(best));
    g_focus = best; g_prio = bp; g_since = now; g_following = true;
    DebugLog("director: " + Shot());
}
}

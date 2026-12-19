#include "Money.h"
#include <kenshi/Globals.h>
#include <kenshi/GameWorld.h>
#include <kenshi/PlayerInterface.h>
#include <kenshi/Platoon.h>
#include <cstdio>

namespace Money
{
namespace
{
    Ownerships* Own()
    {
        Faction* f = (ou && ou->player) ? ou->player->getFaction() : NULL;
        if (!f) return NULL;
        // Faction.h can't be included (boost::thread), so read
        // Faction::factionOwnerships by its offset from that header (0x80).
        return *reinterpret_cast<Ownerships**>(reinterpret_cast<char*>(f) + 0x80);
    }
}
int  Get() { Ownerships* o = Own(); return o ? o->getMoney() : 0; }
bool Take(int amount)
{
    Ownerships* o = Own();
    if (!o || o->getMoney() < amount) return false;
    o->takeMoney(amount);
    return true;
}
void Add(int amount) { Ownerships* o = Own(); if (o && amount > 0) o->addMoney(amount); }
const char* Fmt(int v)
{
    static char b[32];
    if (v >= 1000) sprintf_s(b, sizeof(b), "%d,%03dc", v / 1000, v % 1000);
    else sprintf_s(b, sizeof(b), "%dc", v);
    return b;
}
}

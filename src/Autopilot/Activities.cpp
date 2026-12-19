#include "Activities.h"
#include <Debug.h>
#include <string>

namespace Activities
{
namespace
{
    // Defaults: everything except travel, which is the one that takes the
    // squad somewhere the player didn't choose.
    bool g_on[COUNT] = { true, true, false, true, true, true, true, true, true, true, true, true, true };
    const char* g_names[COUNT] = { "Retreat", "Medic", "Travel", "Looting", "Recruiting", "Trading", "Picking fights", "Squads", "Slaving", "Follow camera", "Taking towns", "Escape & rebel", "Training" };
}

bool On(Id a)            { return a >= 0 && a < COUNT && g_on[a]; }
const char* Name(Id a)   { return (a >= 0 && a < COUNT) ? g_names[a] : "?"; }
void Set(Id a, bool on)
{
    if (a < 0 || a >= COUNT || g_on[a] == on) return;
    g_on[a] = on;
    DebugLog(std::string("activity ") + g_names[a] + (on ? " on" : " off"));
}
void Toggle(Id a) { Set(a, !On(a)); }
}

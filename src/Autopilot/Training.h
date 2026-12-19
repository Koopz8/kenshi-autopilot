// Training.h - getting stronger on purpose.
//
// Keeps a snapshot of every member's combat stats and reports what they've
// gained (in the chronicle, once an in-game day, and in the panel). When the
// squad has nothing else to do and there are training dummies nearby, members
// who can still learn from a dummy go and hit it.

#pragma once

#include <string>

class ActivePlatoon;
class Character;

namespace Training
{
    void Tick(ActivePlatoon* squad, bool busy);
    std::string Status();                 // "Squad skill 12.4 (+3.1 this session)"
    std::string Gains(int maxNames);      // "Pato attack +4, toughness +2; Slick ..."
    float SquadSkill(ActivePlatoon* squad);
    int  TrainAtDummies(ActivePlatoon* squad, std::string* report);   // members sent
}

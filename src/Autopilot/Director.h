// Director.h - a camera that follows the action.
//
// Each tick it picks the most interesting member of the lead squad (someone
// fighting, then someone carrying a captive or body, then whoever leads the
// walk) and has the game camera follow them. A shot is held for a few seconds
// so it doesn't flick about, and if the player grabs the camera it backs off.

#pragma once

#include <string>

class ActivePlatoon;
class Character;

namespace Director
{
    void Tick(ActivePlatoon* squad);
    std::string Shot();                     // e.g. "Camera on Pato (fighting)"
    Character* Focus();
    void Stop();
}

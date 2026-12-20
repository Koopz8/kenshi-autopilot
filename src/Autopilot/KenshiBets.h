// KenshiBets.h - stream mode for the Kenshi Bets stream.
//
// Off unless <Kenshi>\kenshibets\run.json exists (and is fresh). Then it:
//   - loads the run's save, or starts a new game from the run's start id
//     and randomises the character editor,
//   - applies the run's goal, doctrine, fight targets, squad name, speed,
//   - hides the panel, keeps the follow camera on, engages the autopilot,
//   - holds the game paused in phase "ready" until kenshibets\go.txt holds
//     the runId, then plays "live" until a wipe, a timeout or a stall,
//   - writes kenshibets\state.json every 2 real seconds (see docs/KENSHI_BETS.md).
//
// Nothing here changes how the autopilot plays; it only drives and watches it.

#pragma once

#include <string>

class ActivePlatoon;

namespace KenshiBets
{
    void Init();                   // startPlugin(): read run.json, hook the char editor
    bool Active();                 // a run spec was found
    void Frame();                  // every GUI frame (title screen on)
    void Tick(ActivePlatoon* lead);// the lead squad's 2 Hz autopilot tick
    void OnChronicle(int kind, const std::string& text);   // Chronicle listener
}

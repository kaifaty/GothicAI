#include "simhooks.h"

namespace SimHooks {

namespace {
BodyArenaCallbacks      gBodyArena{};
BodyTrajectoryCallbacks gBodyTrajectory{};
BodyReplayCallbacks     gBodyReplay{};
NavDemosCallbacks       gNavDemos{};
NpcDayJournalCallbacks  gNpcDayJournal{};
}

void setBodyArena(const BodyArenaCallbacks& cb) noexcept           { gBodyArena = cb; }
void setBodyTrajectory(const BodyTrajectoryCallbacks& cb) noexcept { gBodyTrajectory = cb; }
void setBodyReplay(const BodyReplayCallbacks& cb) noexcept         { gBodyReplay = cb; }
void setNavDemos(const NavDemosCallbacks& cb) noexcept             { gNavDemos = cb; }
void setNpcDayJournal(const NpcDayJournalCallbacks& cb) noexcept   { gNpcDayJournal = cb; }

const BodyArenaCallbacks&      bodyArena() noexcept      { return gBodyArena; }
const BodyTrajectoryCallbacks& bodyTrajectory() noexcept { return gBodyTrajectory; }
const BodyReplayCallbacks&     bodyReplay() noexcept     { return gBodyReplay; }
const NavDemosCallbacks&       navDemos() noexcept       { return gNavDemos; }
const NpcDayJournalCallbacks&  npcDayJournal() noexcept  { return gNpcDayJournal; }

} // namespace SimHooks

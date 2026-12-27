#pragma once
#include <cstdint>

namespace enemies {

// An enemy is after you: one has you as its target (keen::actor::StateFlag HasAggro) or attacks you (InCombat), as the
// server tells this client. False when that can't be read. client: ui::Client().
bool AfterYou(void* client);

// The states last read, 0: none (the dev bridge).
uint64_t LastStates();

} // namespace enemies

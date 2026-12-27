// Whether an enemy is after you.
//
// The server keeps a state mask for every actor (keen::ecs::BaseActor.currentState). For a player, HasAggro is on while an
// enemy has them as its target (post_enemy_combat_targets), and InCombat from that enemy's first attack until it gives up or
// dies (actor_in_combat). The server sends the mask with NetworkActor, and actor_network_to_client puts it into your
// ClientActor: the same read in your own world, in one you host and in one you joined. The game's own combat camera reads
// InCombat there too (re/atlas/ecs.md; the client's storage and lookup as Town Portals uses them).
#include <windows.h>
#include "enemies.h"
#include "layout_table.h"
#include "log.h"

namespace enemies {
namespace {

using ComponentFn = void* (*)(void* out, void* storage, uint32_t type, uint32_t entity);
constexpr uint32_t kClientActor = 0x3b912d39; // the game's id of keen::ecs::ClientActor (the type's hash, its low half)
uint64_t g_states = 0;

template <class T> T At(const void* p, uint64_t offset) { return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(p) + offset); }

} // namespace

bool AfterYou(void* client)
{
    using find_layout::F;
    g_states = 0;
    if (!F.fight || !client)
        return false;
    __try {
        void* storage = At<void*>(client, F.clientStorage);
        const uint32_t handle = At<uint32_t>(client, F.clientPlayer);
        if (!storage || !handle)
            return false;
        void* found[3] = {};
        reinterpret_cast<ComponentFn>(F.componentById)(found, storage, kClientActor, (handle & 0x3f) + 1);
        if (!found[0])
            return false;
        g_states = At<uint64_t>(found[0], F.actorState);
        return (g_states & (1ull << F.stateHasAggro | 1ull << F.stateInCombat)) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        static bool logged = false;
        if (!logged) {
            logged = true;
            Log("fights: your character's state could not be read, the shortcut also opens the search in a fight");
        }
        return false;
    }
}

uint64_t LastStates() { return g_states; }

} // namespace enemies

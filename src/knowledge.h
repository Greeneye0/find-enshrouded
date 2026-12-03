#pragma once
#include <cstdint>

// What the player has unlocked: the game keeps the player's knowledge as plain arrays of ids, and
// an unlocked recipe's id is among them (an NPC's crafting menu shows exactly those recipes).
namespace knowledge {

// Reads the player's knowledge again (cheap once found). isRecipe tells recipe ids, which is how
// the arrays are recognized. False if none is found; the game may not have received it yet.
// The game's own G38Knowledge object (inv::KnowledgeResource), or null. With it, what the local player has unlocked
// is read from the game's own table (registry + 0x98 -> the player's slot, a map of knowledge id -> state; a recipe
// is unlocked when bit 0 of its id's state is set, as the game's own Sys_unlocked_recipes_ui tests it) and nothing
// below ever searches memory. Without it, the arrays found by scanning are used as before.
void SetSource(void* g38Knowledge);
bool FromGame(); // the game's table is being read (the last Refresh could)
// It never searches the game's memory itself: when nothing is found it asks for a scan (ScanStep).
bool Refresh(bool (*isRecipe)(uint32_t));
bool Ready();
bool Known(uint32_t id);
// Known; if not, and the last scan is older than 30 seconds, a scan is asked for (the arrays found earlier may be a
// copy the game left behind when the list grew) and the answer stays "no" until it is through.
bool KnownOrAsk(uint32_t id);
// The search for the arrays goes through some hundred MB of game memory, 0.2-0.6 s in one go (a frozen game each
// time the search opened: HadToRegister, 2026-11-25). It is done a slice at a time: call every frame with the
// milliseconds it may take. True in the call that finishes a scan: what is Known may have changed.
bool ScanStep(bool (*isRecipe)(uint32_t), double budgetMs);
bool ScanPending();

} // namespace knowledge

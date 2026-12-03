#pragma once
#include <cstdint>
#include <vector>

// Which workshop (an NPC's trade or a crafting station) makes an item, from the game's own recipe
// registry: read once from the loaded game data, then kept for the session.
namespace recipes {

// Recipe field offsets from the game's type reflection (call once, after reflect::Init).
void ReadLayout();

// Finds the recipe registry in the game data that holds anyGameData (an ItemInfo record will do).
// Returns false if it isn't there; Load can be called again later.
bool Load(const void* anyGameData);
bool Loaded();
// The same from the game's own g38_items::RecipeRegistry object (inv::RecipeRegistryResource): its + 0x20 points at
// the loaded keen::RecipeRegistryResource, whose recipes array is read as it is, with no search. False if the registry
// isn't loaded or doesn't look as expected (search for it then).
bool LoadFromRegistry(const void* recipeRegistry);
// The same search a slice at a time (it goes through about 490 MB, half a second in one go): call every frame with
// the milliseconds it may take. True in the call that finishes it; Loaded() then says whether the recipes are there.
bool LoadStep(const void* anyGameData, double budgetMs);

// Workshops (0 never: that is your own crafting menu) whose recipes make itemId.
const std::vector<uint32_t>* MadeBy(uint32_t itemId);

// The items a workshop's recipes make.
const std::vector<uint32_t>* Makes(uint32_t workshop);

bool IsWorkshop(uint32_t workshop);

// Every item a recipe makes (with repeats), your own crafting menu's too.
const std::vector<uint32_t>& AllOutputs();

// Any recipe's id (also those of your own crafting menu).
bool IsRecipe(uint32_t id);

// The recipes of a workshop that make itemId (their recipe ids).
const std::vector<uint32_t>* RecipeIds(uint32_t workshop, uint32_t itemId);

// dev: every recipe making itemId, with its unlock rule and whether known() holds its ids.
void DevDescribe(uint32_t itemId, bool (*known)(uint32_t));

} // namespace recipes

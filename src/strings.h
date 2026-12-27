#pragma once
#include <cstdint>
#include <string>

// Find's own texts in the game's language. Names of items, perks, item types, categories and
// rarities come from the game itself; these are the few texts the game has no words for.
namespace strings {

enum Id {
    Title,          // the dialog's title and its confirm button: "Find"
    TypePrompt,     // shown before anything is typed
    NotInBase,      // outside a base
    NoMatch,        // %s: what was typed
    Hint,           // key hints under the buttons
    HintClose,      // the same outside a base
    KindCategory,   // labels before a kind
    KindRarity,
    KindPerk,
    KindItemType,
    KindChest,
    Instruments,    // categories the game has no category text for
    FishingRods,
    AnimalFood,
    WeaponGems,
    NoChests,       // inside a base without storage chests
    MadeHere,       // an item no chest holds that an NPC or station of the base makes
    MadeHereLocked, // the same, but the recipe isn't unlocked yet
    PlacedHere,     // an item that stands in the base (a station, bed, torch...)
    SkillPrompt,    // the Skills page: shown before anything is typed
    SkillNoMatch,   // the Skills page: %s, what was typed
    SkillsUnreadable, // the Skills page: its skills can't be read (game data not found)
    ExactMatch,     // the dialog's toggle: only names holding the whole text
    LevelN,         // %d: an item level, as a kind ("Level 55": items at that level, now or once fully upgraded)
    KindEffect,     // label before what a food or potion gives ("Effect: Maximum Oxygen")
    InFight,        // the shortcut pressed with an enemy after you
    Count
};

const char* Get(Id id);

// "996 in 1 chest", "12 items in 3 chests": counts with the right plural forms.
std::string ItemCount(uint32_t amount, int chests);
std::string KindCount(uint32_t items, int chests);

// "placed here", with how many when more than one: "placed here (3)".
std::string PlacedCount(int count);

// "Exact match hides 32 results.": how many more there would be without Exact match.
std::string HiddenCount(int count);

// Picks the language from the game's own "Cancel" text. Call once the UI texts are loaded.
void Detect();
const char* Language();

} // namespace strings

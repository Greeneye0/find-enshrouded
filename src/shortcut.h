#pragma once
// What the search's shortcut does where you are (tools/shortcut-tests.cpp). No game code in here.
//
// On a controller the shortcut is LB+X, and those are block and attack: in a fight Find kept the attack from the game and
// opened once LB came up (a co-op player, through FrostdevFelup, 2026-12-27). So while you play the shortcut is Find's only
// where there is something to search and no enemy is after you. Anywhere else the game gets the buttons and keys.
#include <cstdint>

namespace shortcut {

enum class Screen { Other, Playing, Inventory, Skills };

struct Place {
    Screen screen = Screen::Other;
    bool inBase = false;
    bool fight = false; // an enemy is after you
};

// The shortcut opens the search here, and is kept from the game.
constexpr bool Opens(const Place& p)
{
    switch (p.screen) {
    case Screen::Skills: return true; // (its skills, wherever you are)
    case Screen::Inventory: return p.inBase; // (block and attack mean nothing there)
    case Screen::Playing: return p.inBase && !p.fight;
    default: return false;
    }
}

constexpr bool Fighting(const Place& p) { return p.screen == Screen::Playing && p.fight; }

enum class Answer { Open, SayNotInBase, SayFight, Nothing };

// pad: pressed on a controller. told: this fight's line was shown already. In a fight a controller's press is block and
// attack far more often than a wish to search, so it gets one line a fight, and none away from your bases.
constexpr Answer AnswerTo(const Place& p, bool pad, bool told)
{
    if (Opens(p)) return Answer::Open;
    if (p.screen == Screen::Other) return Answer::Nothing;
    if (Fighting(p) && pad && (told || !p.inBase)) return Answer::Nothing;
    return p.inBase ? Answer::SayFight : Answer::SayNotInBase;
}

// The game's sign of an enemy after you can drop out for a moment, and LB is often still held after the last blow.
constexpr uint64_t kFightOverMs = 3000;

struct Fight {
    bool on = false;
    bool told = false;
    uint64_t last = 0;
    bool Update(bool enemy, uint64_t now)
    {
        if (enemy) {
            on = true;
            last = now;
        } else if (on && now - last > kFightOverMs) {
            on = told = false;
        }
        return on;
    }
};

} // namespace shortcut

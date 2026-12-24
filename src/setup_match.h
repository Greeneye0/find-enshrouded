#pragma once
// Telling keen::ecs::InventorySetup (which pages a chest or a character has) from the other components of an entity.
// Type numbers change with every session, so it is told by its contents: 16 page entity ids, then at +64 the 16
// kinds of those pages (keen::InventoryCategory, 0 Invalid .. 5 Virtual). Kept free of the game's functions for the
// offline tests (tools/setup-match-tests.cpp).
#include <cstdint>

namespace inv::detail {
constexpr int kSetupPages = 16;
constexpr uint32_t kFirstPageEntity = 0x400; // player entities use ids 1..0x3ff
constexpr uint8_t kLastPageKind = 5;
constexpr uint8_t kEquipmentKind = 2;

// Whether these can be an InventorySetup's links at all: every kind is one the game has. A Position read as links
// holds coordinates there: whole meters pass for entity ids in a base 1024 m or more from the map's edge, and the
// next entity's for kinds, but not all sixteen of them.
inline bool SetupShape(const uint8_t kinds[kSetupPages])
{
    for (int k = 0; k < kSetupPages; ++k)
        if (kinds[k] > kLastPageKind)
            return false;
    return true;
}

// How many of the links are pages with an inventory; 0 when it isn't an InventorySetup.
template <class HasInventory>
int SetupScore(const uint32_t ids[kSetupPages], const uint8_t kinds[kSetupPages], HasInventory&& hasInventory)
{
    if (!SetupShape(kinds))
        return 0;
    int score = 0;
    for (int k = 0; k < kSetupPages; ++k)
        if (ids[k] >= kFirstPageEntity && kinds[k] >= 1 && hasInventory(ids[k]))
            ++score;
    return score;
}

// Every character's InventorySetup links the character itself as its equipment page.
inline bool LinksOwnEquipment(const uint32_t ids[kSetupPages], const uint8_t kinds[kSetupPages], uint32_t playerId)
{
    if (!SetupShape(kinds))
        return false;
    for (int k = 0; k < kSetupPages; ++k)
        if (ids[k] == playerId && kinds[k] == kEquipmentKind)
            return true;
    return false;
}
} // namespace inv::detail

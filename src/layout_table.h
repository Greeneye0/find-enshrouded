#pragma once
// Find's game layout: every game value it depends on, found in the running build by layout::Table (layout.h;
// tools/patchsim/DESIGN.md). The same Resolve runs in the game and in the offline replay (tools/patchsim/replay). A
// value that is not found is missing, never a stale number: the features that need it switch off. (reflect.cpp's
// lookups used to fall back to the 2026-11-04 numbers; those fallbacks are gone.)
#include "layout.h"

namespace find_layout {

struct Layout {
    // ---- the search: hooks, the game client, the world, items ----
    uint8_t *playState, *spatial, *loop, *dispatch, *dual;
    void** g;
    uint64_t clientWorld, clientPlayer, uiClientPerks, uiScreen, worldPlayerPos, worldPermissions, worldBases, clientView;
    uint64_t uiValueSize, uiValueLoca, uiValueValue;
    uint64_t itemName, itemRarity, itemCaption, itemCategory, itemPerkIds, itemUiValues, itemUiBuffValues, itemLevelRange;
    uint64_t itemPlacedEntity, itemIcon, itemWeaponType, itemAmmoType, itemMaxStack, itemDebugName;
    uint8_t *viewInit, *getEntityComponent, *getEntity, *itemLookup;
    // ---- the dialog ----
    uint8_t *project, *begin, *end, *setSize, *uiCtx, *image, *drawImage, *dialog, *dialogInit, *locaText, *closeKeyboard;
    uint8_t *slot, *nineSlice, *drawItemIcon, *drawListImage, *getDrawList, *drawListNineSlice;
    uint8_t *beginLabel, *endLabel, *rowEnd, *fieldState, *setEditText;
    uint64_t assetSmallText, assetMarkerFill, assetMarkerOutline, assetMarkerIcon, assetMarkerFillColour, assetSoftGlow, assetRingGlow;
    uint64_t assetBoxInnerGlow, assetGlowBoxSmall, assetBoxTicked, assetBoxEmpty, assetRoundedBox, assetStorageIcon;
    uint64_t locaCategory[17];          // per keen::ItemCategory: the bundle offset of its crafting category name (0: none)
    uint64_t locaRarity[5];             // per rarity 1..4: the bundle offset of its name (0: none)
    // ---- the hint bar ----
    uint8_t *hintBar, *hintEntry, *buttonHints;
    uint64_t hintEntrySize, uiBindings; // uiBindings: *(G + 0xd0) + 0x10 + this
    // ---- skills ----
    uint8_t *treePage, *beginLayer, *endLayer, *pushDepth, *popDepth, *named, *menuTabSite;
    uint64_t menuTab;
    int screenSkillTree, screenSkillTreeRespec;
    uint64_t skillTree, nodeHighlight, nodeRoot, nodeSimple, nodeActive, nodePassive, classHints, hintSize, hintDegrees;
    uint64_t treeRecords, recordBits, recordSlots, recordValues, recordStride; // every node of the tree (skill_nodes.h)
    // ---- recipes ----
    uint64_t recipeSize, recipeId, recipeWorkshop, recipeInputs, recipeOutputs, recipeDebugName, stackSize, stackItem, outputSize;
    // ---- the 3D glow (render model pulse) ----
    uint8_t *next, *setter, *instance, *colour, *palette1, *palette2, *create, *transform, *remove, *sdfDelete, *bind, *upload, *stage;

    // ---- an enemy after you (enemies.cpp) ----
    uint8_t* componentById;
    uint64_t clientStorage, actorState, stateHasAggro, stateInCombat;

    // ---- features ----
    bool search, keys, chest, dialog_, icons, slots, crafting, hintLine, tabFill, hintBar_, skills, skillsPage, skillsAll, recipes, native, staging,
        words, markers, fight;
};

extern Layout F;

void Resolve(layout::Table& t);

} // namespace find_layout

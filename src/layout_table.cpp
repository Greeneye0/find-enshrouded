// Find's game layout (see layout_table.h). No game state is touched here: only the exe's code and data are read, so
// this file also builds into the offline replay (tools/patchsim/replay).
#include "layout_table.h"
#include <cstdio>

namespace find_layout {

Layout F{};

namespace {

// ---- the search ----
// doPlayStateUi and UiDispatch by the code after their first bytes (Auto Loot, Creative Mode and Quick Deposit may hook
// them first): the function starts 18 / 13 bytes before.
constexpr char kPlayStateAfter[] = "48 8B 05 ?? ?? ?? ?? 48 8B 88 D0 00 00 00 48 8B 01 48 85 C0 0F 84 ?? ?? ?? ?? 4D 89 73 C8 4C 8B 70 38";
constexpr char kSpatial[] = "48 89 54 24 10 55 57 41 56 48 8D AC 24 00 FE FF FF";
constexpr char kLoopBody[] = "48 81 EC ?? ?? 00 00 48 8D 81 ?? ?? 03 00 48 8B F9 48 8B C8";
constexpr char kDispatchAfter[] = "48 81 EC ?? ?? 00 00 0F B6 02 48 8B F2 FF C8 48 8B F9";
constexpr char kDual[] = "88 4C 24 08 55 53 56 57 41 54 41 55 41 ?? 48";
constexpr char kG[] = "48 8B 05 ?? ?? ?? ?? 48 8B 88 D0 00 00 00";
// engine offsets read from code (tools/patchcheck/dispsig.py, both sites must agree)
constexpr char kWorld1[] = "8B 8F ?? ?? ?? ?? 33 DB 0F 10 72 04", kWorld2[] = "83 B9 ?? ?? ?? ?? 00 8B FA 48 8B D9";
constexpr char kPlayer1[] = "39 BF ?? ?? ?? ?? 75 ?? 4C 39 7C 24 58", kPlayer2[] = "8D 8F ?? ?? ?? ?? E8 ?? ?? ?? ?? 89 43 10";
constexpr char kPerks1[] = "8B 92 ?? ?? ?? ?? 41 8B 4D 00 E8 ?? ?? ?? ??", kPerks2[] = "8B 92 ?? ?? ?? ?? 41 8B 0F E8 ?? ?? ?? ?? 48 85 C0";
constexpr char kScreen1[] = "80 BB ?? ?? ?? ?? 30 74 ?? 45 32 F6", kScreen2[] = "80 BF ?? ?? ?? ?? 01 75 ?? 4D 85 C0";
constexpr char kPos1[] = "11 8F ?? ?? ?? ?? 4D 89 AF ?? ?? ?? ??";
constexpr char kPos2[] = "89 BB ?? ?? ?? ?? 48 89 BB ?? ?? ?? ?? 48 89 BB ?? ?? ?? ?? C7 83 ?? ?? ?? ?? 00 00 80 3F";
constexpr char kPerm1[] = "8D 87 ?? ?? ?? ?? 40 88 7D 88 48 8D 54 24 40 48 89 7D 90 49 8B CD 48 C7 44 24 48 10 00 00 00";
constexpr char kPerm2[] = "8D 97 ?? ?? ?? ?? 49 8B 0C 24 E8 ?? ?? ?? ??";
constexpr char kBases1[] = "89 87 ?? ?? ?? ?? 49 8B 04 24 48 89 44 24 60";
constexpr char kBases2[] = "48 8B ?? ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B ?? 08 E8 ?? ?? ?? ?? 48 8B ?? ?? 3E 00 00";
constexpr char kView1[] = "11 87 ?? ?? ?? ?? 81 F9 D0 02 00 00", kView2[] = "8B 86 ?? ?? ?? ?? 4C 8B B5 ?? ?? ?? ??";
// the inventory's functions (Quick Deposit / Creative Mode may hook the first bytes: found by the code after them)
constexpr char kViewInitAfter[] = "41 56 41 57 48 83 EC 60 4C 8B 09 48 8B D9";
constexpr char kGetEntityComponent[] = "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 48 8B C3 48 83 C4 20 5B C3 CC CC CC CC CC CC CC CC CC 4C 8B D1";
constexpr char kGetEntity[] = "40 53 48 83 EC 20 48 8B 01 89 54 24 38 48 8D 54 24 38 48 8B 58 30 48 8D 8B 48 01 00 00 E8 ?? ?? ?? ?? 48 3B 83 58 01 00 00 "
                              "73 ?? 48 8B 8B 88 01 00 00 48 8D 04 C1 48 85 C0 74 ?? 48 8B 00 48 83 C4 20 5B C3 33 C0 48 83 C4 20 5B C3 CC CC CC CC 40 53";
constexpr char kItemLookupAfter[] = "48 8D 54 24 30 E8 ?? ?? ?? ?? 48 85 C0 74 ?? 48 8B 00 48 83 C4 28 C3";

// ---- an enemy after you ----
// The component of an entity by its type's id: (out, storage, id, entity). The game hands it the client's own storage,
// [client + ??], at both sites.
constexpr char kComponentById[] = "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 20 57 48 83 EC 30 48 8B E9";
constexpr char kStorage1[] = "49 8B 95 ?? ?? ?? ?? 44 8B CB E8 ?? ?? ?? ?? 48 8B 30", kStorage2[] = "49 8B 97 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 18";

// ---- the dialog ----
constexpr char kProject[] = "4C 8B DC 53 48 81 EC 10 01 00 00 F3 0F 10 2D ?? ?? ?? ??";
constexpr char kBegin[] = "40 53 48 83 EC 20 48 8B 05 ?? ?? ?? ?? 48 8B D9 45 33 C0";
constexpr char kEnd[] = "48 89 5C 24 18 48 89 74 24 20 57 48 83 EC 60 80 79 20 00";
constexpr char kSetSize[] = "48 89 54 24 08 0F 57 C0 F3 0F 10 54 24 08";
constexpr char kUiCtx[] = "48 8B 05 ?? ?? ?? ?? C3 CC CC CC CC CC CC CC CC 4C 8B 41 28";
constexpr char kImage[] = "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 60 41 0F 10 10 33 C0 C7 44 24 30 97 69 E8 F9 48 89 44 24 34 48 8B D9 49 8B 48 08 48 8B "
                          "FA 89 44 24 3C 66 48 0F 7E D0 48 0B C8 0F 10 44 24 30 0F 11 54 24 40 0F 11 44 24 50 75 ?? 48 83 C3 10 EB ?? 48 8B 43 10 48 8D 54 "
                          "24 40 48 83 C3 10 45 33 C0";
constexpr char kDrawImage[] = "4D 8B 09 45 8B 00 E9 ?? ?? ?? ?? CC";
constexpr char kDialogBody[] = "48 81 EC ?? ?? 00 00 48 89 ?? 18 48 8D 51 20";
constexpr char kDialogInit[] = "48 83 EC 28 0F 10 0D ?? ?? ?? ?? 48 C7 41 30 0A 00 00 00";
constexpr char kLocaAfter[] = "48 8D AC 24 F0 F8 FF FF 48 81 EC 10 08 00 00 4C 8B F1 48 C7 85 F0 00 00 00 40 00 00 00";
constexpr char kCloseKeyboard[] = "48 89 5C 24 08 48 89 74 24 18 89 54 24 10 57 48 83 EC 50 0F 10 05 ?? ?? ?? ?? 8B C2 C7 44 24 20 27 00 00 00 83 E0 0F";
constexpr char kSlot[] = "48 8B C4 55 41 57 48 8D A8 D8 FD FF FF";
constexpr char kNineSlice[] = "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 20 57 48 83 EC 30 48 8B F2";
constexpr char kItemIcon[] = "48 89 5C 24 10 48 89 6C 24 20 57 48 83 EC 50 49 8B D9 49 8B F8 48 8B E9 4D 85 C0 75 12 32 C0";
constexpr char kDrawListImage[] = "48 89 5C 24 18 56 48 83 EC 50 0F B6 81 ?? ?? ?? ?? 4D 8B D9 45 8B D0 48 8B F2 48 8B D9 84 C0 74";
constexpr char kGetDrawList[] = "48 85 C9 74 0E 83 79 08 04 75 08 48 8B 81 ?? ?? ?? ?? C3 33 C0 C3";
constexpr char kDrawListNineSlice[] = "48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 48 81 EC 00 01 00 00 4C 8B 19 48 8B F2 48 8B 9C 24 38 01 00 00 48 8B F9";
constexpr char kBeginLabel[] = "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 50 48 8B DA 41 0F B6 F9";
constexpr char kEndLabel[] = "40 55 56 57 48 8D 6C 24 B9 48 81 EC F0 00 00 00 0F 29 BC 24 B0 00 00 00";
// (the second: up to 11-04) both: "lea rcx, [rbp+x]; call EndWidget" at +4
constexpr char kRowEnd[] = "48 8D 4D ?? E8 ?? ?? ?? ?? 80 BD ?? ?? 00 00 00 48 8B B4 24 ?? ?? 00 00 74 ?? 33 D2";
constexpr char kRowEndOld[] = "48 8D 4D A0 E8 ?? ?? ?? ?? 48 8B B4 24 00 0C 00 00 44 38 7D 28";
constexpr char kFieldState[] = "40 53 48 83 EC 30 48 8B 49 08 4C 8D 0D ?? ?? ?? ?? 44 89 44 24 20 41 B8 90 19 00 00";
constexpr char kSetEditText[] = "48 89 5C 24 10 48 89 6C 24 18 56 57 41 56 B8 40 18 00 00";

// ---- the hint bar ----
// the UI's input bindings (*(G + 0xd0) + 0x10 + this; 0xf26c up to 11-04, 0xf57c since 12-01; tools/patchcheck/dispsig.py)
constexpr char kBindings1[] = "8D 82 ?? ?? ?? ?? 0F 10 00 48 8D 54 24 40", kBindings2[] = "8D 81 ?? ?? ?? ?? 0F 10 00 48 8D 4C 24 20";
constexpr char kHintStep[] = "48 FF C6 49 83 C6 ?? 49 3B 74 24 08";
constexpr char kHintBar[] = "48 89 5C 24 20 55 56 57 41 54 41 55 48 8D 6C 24 C9 48 81 EC B0 00 00 00";
constexpr char kHintEntryBody[] = "48 81 EC ?? ?? 00 00 F6 41 1A 04";
constexpr char kButtonHints[] = "48 8B C4 48 89 58 10 48 89 70 18 55 57 41 56 48 8D A8 ?? FA FF FF 48 81 EC ?? 06 00 00 44 0F 29";

// ---- skills ----
constexpr char kTreePage[] = "48 8B C4 89 50 10 89 48 08 55 56 57 41 54 41 55 41 56 41 57 48 8D A8 ?? ?? FF FF";
constexpr char kBeginLayer[] = "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 50 48 8B 05 ?? ?? ?? ?? 45 8B D9 44 8B 8C 24 80 00 00 00 41 0F B6 D8";
constexpr char kEndLayer[] = "40 53 48 83 EC 20 48 89 74 24 38 48 8B D9 48 8B 35 ?? ?? ?? ?? 48 89 7C 24 40 48 8B 79 10 48 8B 09 E8";
constexpr char kPushDepth[] = "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B 1D ?? ?? ?? ?? 48 8B F1 0F B6 FA 48 8B 4B 18 E8";
constexpr char kPopDepth[] = "48 8B 0D ?? ?? ?? ?? 48 8B 49 18 E9 ?? ?? ?? ?? 48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B F9 45 33 C0";
constexpr char kNamed[] = "48 89 5C 24 08 57 48 83 EC 20 48 8B 05 ?? ?? ?? ?? 48 8B F9 48 8B DA 45 33 C0 48 8B 52 10 48 8B 48 18 48 89 0F 48 C7 47";
constexpr char kMenuTab[] = "48 C7 85 ?? ?? ?? ?? 04 00 00 00 49 8D ?? ?? ?? ?? ?? B9 ?? ?? ?? ?? 48 0F 45 C8 0F B6 01 83 F8 06 0F 87";
// The Skills page's Init (140d6e220): the map of node records it fills the page from, and where the page keeps it.
constexpr char kRecordMap[] = "48 8D 4A ?? E8 ?? ?? ?? ?? 48 8B D8 49 3B 46 ?? 0F 84 ?? ?? ?? ?? 41 BC ?? ?? 00 00 0F B7 87";
constexpr char kRecordValues[] = "49 8B 46 ?? 48 8D 54 24 ?? 48 6B CB ??";
constexpr char kTreeRecords[] = "4C 89 B7 ?? ?? 00 00 49 8B E3 41 5F 41 5E 41 5C 5F 5E C3";

// ---- the 3D glow ----
constexpr char kNext[] = "40 57 48 83 EC 20 4C 8B 01 48 8B FA 8B 41 08 4C 8B C9 49 3B 80 ?? 08 00 00";
constexpr char kSetter[] = "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 41 56 48 83 EC 20 33 DB 4D 8B F0 48 8B FA 48 8B F1 48 39 5A 08 76 46 66 66 0F 1F "
                           "84 00 00 00 00 00 48 8B 07 41 B0 01 48 8B CE 8B 14 98 E8 ?? ?? ?? ?? 48 85 C0 74 1D 49 8B 0E 0F B6 14 0B 38 50 78";
constexpr char kInstance[] = "85 D2 74 29 48 8B 81 C8 01 00 00 44 8B C2 41 81 E0 FF FF FF 00 C1 EA 18";
constexpr char kColour[] = "40 53 48 83 EC 70 F3 0F 10 05 ?? ?? ?? ?? 48 8B D9 0F 29 74 24 60 0F 29 7C 24 50";
constexpr char kPalette1[] = "8B 53 64 E8 ?? ?? ?? ?? 0F 28 C6 0F 28 CE 0F 28 D6 0F 10 18";
constexpr char kPalette2[] = "8B 53 64 E8 ?? ?? ?? ?? 0F 28 C6 48 8D 8D ?? ?? ?? ?? 0F 28 CE 0F 28 D6 48 8B D3";
constexpr char kCreate[] = "40 55 57 41 54 41 56 41 57 48 83 EC 30";
constexpr char kTransform[] = "48 8B C4 44 88 48 20 4C 89 40 18 55";
constexpr char kDelete[] = "48 89 6C 24 20 57 41 54 41 56 48 83 EC 30";
constexpr char kSdfDelete[] = "85 D2 0F 84 ?? ?? ?? ?? 89 54 24 10 4C 8B DC 49 89 4B 08 55 53 56 49 8D 6B C8 48 81 EC 20 01 00 00 4C 8B 01 8B C2 48 8B F1 25 "
                              "FF FF 0F 00";
constexpr char kBind[] = "48 89 5C 24 18 48 89 6C 24 20 56 41 54 41 57 48 83 EC 20 45 33 E4";
constexpr char kUpload[] = "48 8B C4 48 89 48 08 55 53 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 88 48 81 EC 78 01 00 00 4C 8B 71 18";
constexpr char kStage[] = "49 8B CC E8 ?? ?? ?? ?? 49 83 BC 24 38 0A 00 00 00 74";

// G: every "mov rax, [rip+d]; mov rcx, [rax+0xd0]" loads the same pointer (two at least).
void** FindG(const layout::Table& t)
{
    uint8_t* text = nullptr;
    size_t size = 0;
    if (!t.Section(".text", text, size)) return nullptr;
    std::vector<uint8_t> code(size);
    t.Src().read(text, code.data(), size);
    static const uint8_t kTail[] = {0x48, 0x8B, 0x88, 0xD0, 0x00, 0x00, 0x00};
    uint8_t* found = nullptr;
    int matches = 0;
    for (size_t i = 0; i + 14 <= code.size(); ++i) {
        if (code[i] != 0x48 || code[i + 1] != 0x8B || code[i + 2] != 0x05 || memcmp(&code[i + 7], kTail, sizeof(kTail)) != 0) continue;
        int32_t disp;
        memcpy(&disp, &code[i + 3], 4);
        uint8_t* target = text + i + 7 + disp;
        if (found && target != found) return nullptr;
        found = target;
        ++matches;
    }
    return matches >= 2 ? reinterpret_cast<void**>(found) : nullptr;
}

// The function holding the code a body pattern matches (its start from the exe's function table).
uint8_t* FunctionHolding(layout::Table& t, const char* name, const char* features, const char* pattern)
{
    const auto& s = t.Src();
    uint8_t* body = s.find ? s.find(pattern) : nullptr;
    uint8_t* fn = body ? t.FunctionOf(body) : nullptr;
    t.Derived(name, features, fn ? int64_t(fn - s.base) : -1, body ? "no function entry" : "signature not found");
    return fn;
}

} // namespace

void Resolve(layout::Table& t)
{
    t.Declare("search", "searching your chests");
    t.Declare("keys", "giving the keyboard back after a search");
    t.Declare("chest", "found items lit in an open chest's window");
    t.Declare("icons", "found items' icons lighting up");
    t.Declare("slots", "found items boxed in a chest");
    t.Declare("crafting", "found items lit in a crafting window");
    t.Declare("hint", "the hint line under the buttons");
    t.Declare("tab", "Tab filling in the search field");
    t.Declare("hintbar", "Find's tip on the Skills page's button bar");
    t.Declare("skills", "skill search");
    t.Declare("skillsPage", "every way to the Skills page");
    t.Declare("skillsAll", "skills that other mods add, past the page's 256");
    t.Declare("recipes", "what a crafting station makes");
    t.Declare("native", "the 3D glow on chests");
    t.Declare("staging", "the glow through walls");
    t.Declare("words", "item categories and rarities in the game's words");
    t.Declare("markers", "the glow's markers and the dialog's pictures");
    t.Declare("fight", "staying closed while an enemy is after you");
    const auto& s = t.Src();
    const char* B = "keen::FbUiBundle";
    const char* I = "keen::ItemInfo";

    // ---- the search ----
    F.playState = t.Function("fn.PlayStateUi", "search", kPlayStateAfter, -18);
    F.spatial = t.Function("fn.SpatialMarkers", "search", kSpatial);
    F.loop = FunctionHolding(t, "fn.UiCommandLoop", "search", kLoopBody);
    F.dispatch = t.Function("fn.UiDispatch", "keys", kDispatchAfter, -13);
    F.dual = t.Function("fn.ChestWindow", "chest", kDual);
    F.g = FindG(t);
    t.Derived("g.slot", "search,skills", F.g ? int64_t(reinterpret_cast<uint8_t*>(F.g) - s.base) : -1, "the loads of G disagree or were not found");
    F.clientWorld = t.Code("client.world", "search", kWorld1, 2, kWorld2, 2, 0x10000, 0x1000000);
    F.clientPlayer = t.Code("client.playerHandle", "search", kPlayer1, 2, kPlayer2, 2, 0x10000, 0x1000000);
    F.uiClientPerks = t.Code("uiClient.perks", "search", kPerks1, 2, kPerks2, 2, 0x10000, 0x1000000);
    F.uiScreen = t.Code("uiClient.screen", "search,skills", kScreen1, 2, kScreen2, 2, 0x100, 0x100000);
    F.worldPlayerPos = t.Code("world.playerPos", "search", kPos1, 2, kPos2, 2, 0x100, 0x100000);
    F.worldPermissions = t.Code("world.permissions", "search", kPerm1, 2, kPerm2, 2, 0x100, 0x100000);
    F.worldBases = t.Code("world.bases", "search", kBases1, 2, kBases2, 3, 0x100, 0x100000);
    F.clientView = t.Code("client.view", "native", kView1, 2, kView2, 2, 0x100, 0x100000);
    F.uiValueSize = t.Size("ImpactUiValue.size", "search", "keen::ImpactUiValue");
    F.uiValueLoca = t.Field("ImpactUiValue.locaId", "search", "keen::ImpactUiValue", "locaId");
    F.uiValueValue = t.Field("ImpactUiValue.value", "search", "keen::ImpactUiValue", "value");
    F.itemName = t.Field("ItemInfo.name", "search", I, "name");
    F.itemRarity = t.Field("ItemInfo.rarity", "search", I, "rarity");
    F.itemCaption = t.Field("ItemInfo.caption", "search", I, "caption");
    F.itemCategory = t.Field("ItemInfo.category", "search", I, "category");
    F.itemPerkIds = t.Field("ItemInfo.perkIds", "search", I, "perkIds");
    F.itemUiValues = t.Field("ItemInfo.uiValues", "search", I, "uiValues");
    F.itemUiBuffValues = t.Field("ItemInfo.uiBuffValues", "search", I, "uiBuffValues");
    F.itemLevelRange = t.Field("ItemInfo.itemLevelRange", "search", I, "itemLevelRange");
    F.itemPlacedEntity = t.Field("ItemInfo.placedEntity", "search", I, "equipment.placedEntity");
    F.itemIcon = t.Field("ItemInfo.iconImage", "search,icons", I, "iconImage");
    F.itemWeaponType = t.Field("ItemInfo.weaponCategoryReference", "search", I, "weaponCategoryReference");
    F.itemAmmoType = t.Field("ItemInfo.ammunitionType", "search", I, "ammunitionType");
    F.itemMaxStack = t.Field("ItemInfo.maxStackSize", "search", I, "maxStackSize");
    F.itemDebugName = t.Field("ItemInfo.debugName", "search", I, "debugName");
    F.viewInit = t.Function("fn.ViewInit", "search", kViewInitAfter, -12);
    F.getEntityComponent = t.Function("fn.GetEntityComponent", "search", kGetEntityComponent);
    F.getEntity = t.Function("fn.GetEntity", "search", kGetEntity);
    F.itemLookup = t.Function("fn.ItemInfoLookup", "search", kItemLookupAfter, -16);
    t.Fixed("ecs.components", "search", 133, "ECS component types are detected on your own entity at run time (DetectPosition); "
                                             "registry, inventory and chest layouts in inventory.cpp are not in the game's types");

    // ---- the dialog ----
    F.project = t.Function("fn.Project", "search", kProject);
    F.begin = t.Function("fn.BeginWidget", "search,skills", kBegin);
    F.end = t.Function("fn.EndWidget", "search,skills", kEnd);
    F.setSize = t.Function("fn.SetSize", "search,skills", kSetSize);
    F.uiCtx = t.Function("fn.UiContext", "search,skills", kUiCtx);
    F.image = t.Function("fn.Image", "search,skills", kImage);
    F.drawImage = t.Function("fn.DrawImage", "search,skills", kDrawImage);
    F.dialog = FunctionHolding(t, "fn.TextDialog", "search", kDialogBody);
    F.dialogInit = t.Function("fn.DialogInit", "search", kDialogInit);
    F.locaText = t.Function("fn.LocaText", "search,skills", kLocaAfter, -18);
    F.closeKeyboard = t.Function("fn.CloseKeyboard", "keys", kCloseKeyboard);
    F.slot = t.Function("fn.ItemSlot", "slots", kSlot);
    F.nineSlice = t.Function("fn.NineSlice", "slots", kNineSlice);
    F.drawItemIcon = t.Function("fn.DrawItemIcon", "crafting", kItemIcon);
    F.drawListImage = t.Function("fn.DrawListImage", "crafting", kDrawListImage);
    F.getDrawList = t.Function("fn.GetDrawList", "crafting", kGetDrawList);
    F.drawListNineSlice = t.Function("fn.DrawListNineSlice", "crafting", kDrawListNineSlice);
    F.beginLabel = t.Function("fn.BeginLabel", "hint", kBeginLabel);
    F.endLabel = t.Function("fn.EndLabel", "hint", kEndLabel);
    F.rowEnd = t.FunctionAny("dialog.buttonRowEnd", "hint", {kRowEnd, kRowEndOld});
    t.Check("dialog.buttonRowEnd", F.rowEnd && t.CallTarget(F.rowEnd + 4) == F.end, "the button row does not end with EndWidget");
    F.fieldState = t.Function("fn.TextFieldState", "tab", kFieldState);
    F.setEditText = t.Function("fn.SetEditText", "tab", kSetEditText);
    t.Fixed("ui.widget", "search,slots,skills", 0x114, "widget +0x70 position, +0x114 rect, +0x6e flags; DrawImageReal's first 12 bytes checked");
    t.Fixed("ui.drawKey", "search", 0x35214, "UI context +0x6ce0 draw list, +0x6ce8 key, +0x6cec pass, the layer table (minimap_layer.h: marks under "
            "the map mod's minimap); the two keys must agree, else the marks draw on the HUD's own layer");
    F.assetSmallText = t.Field("assets.smallText", "search", B, "namedStyles.defaultStyle");
    F.assetMarkerFill = t.Field("assets.markerFill", "markers", B, "icons.genericIcons.hudMarkerFill");
    F.assetMarkerOutline = t.Field("assets.markerOutline", "markers", B, "icons.genericIcons.hudMarkerOutline");
    F.assetMarkerIcon = t.Field("assets.markerIcon", "markers", B, "icons.genericIcons.hudMarkerQuestionMark");
    F.assetMarkerFillColour = t.Field("assets.markerFillColour", "markers", B, "hud.spatial.attentionMarkerQuestionFill");
    F.assetSoftGlow = t.Field("assets.circleSoftGlow", "markers", B, "primitives.circleSoftGlow");
    F.assetRingGlow = t.Field("assets.ringSoftGlow", "markers,skills", B, "primitives.ringSoftGlow");
    F.assetBoxInnerGlow = t.Field("assets.boxInnerGlow", "slots,crafting", B, "primitives.boxInnerGlow");
    F.assetGlowBoxSmall = t.Field("assets.glowBoxSmall", "slots,crafting", B, "primitives.glowBoxSmall");
    F.assetBoxTicked = t.Field("assets.boxTicked", "search", B, "icons.genericIcons.fulfilled");
    F.assetBoxEmpty = t.Field("assets.boxEmpty", "search", B, "icons.genericIcons.unfulfilled");
    F.assetRoundedBox = t.Field("assets.roundedBoxSmall", "search", B, "primitives.roundedBoxSmall");
    F.assetStorageIcon = t.Field("assets.star5", "search", B, "icons.genericIcons.star5");

    // ---- the game's words: missing names give 0 and Find's own text (never another text) ----
    {
        static const char* const categories[17] = {nullptr, "equipment", "weapons", "tools", nullptr, nullptr, "buildTools", "consumables",
                                                   "ammunition", "materials", "blueprints", "currency", "collectible", nullptr, "petFood",
                                                   nullptr, nullptr};
        static const char* const rarities[5] = {nullptr, "rpgTerms.rarityUncommon", "rpgTerms.rarityRare", "rpgTerms.rarityEpic",
                                                "rpgTerms.rarityLegendary"};
        const uint64_t links = t.Field("assets.locatags", "words", B, "locatags");
        const uint64_t crafting = t.Field("locatags.categories", "words", "keen::FbUiLocaLinks", "crafting.categories");
        for (int i = 0; i < 17; ++i) {
            if (!categories[i] || !links || !crafting) continue;
            char name[64];
            snprintf(name, sizeof(name), "loca.category.%s", categories[i]);
            const uint64_t f = t.Field(name, "", "keen::FbUiLocaCraftingCategories", categories[i]);
            F.locaCategory[i] = f ? links + crafting + f : 0;
        }
        for (int i = 1; i < 5; ++i) {
            char name[64];
            snprintf(name, sizeof(name), "loca.%s", rarities[i]);
            const uint64_t f = t.Field(name, "", "keen::FbUiLocaLinks", rarities[i]);
            F.locaRarity[i] = links && f ? links + f : 0;
        }
    }

    // ---- the hint bar ----
    F.hintEntrySize = t.Imm("hint.entrySize", "hintbar", kHintStep, 6, 1, 0x40, 0x80);
    t.Check("hint.entrySize", F.hintEntrySize % 8 == 0, "not a multiple of 8");
    F.hintBar = t.Function("fn.HintBar", "hintbar", kHintBar);
    F.hintEntry = FunctionHolding(t, "fn.HintEntry", "hintbar", kHintEntryBody);
    F.buttonHints = t.Function("fn.ButtonHints", "hintbar", kButtonHints);
    F.uiBindings = t.Code("ui.bindings", "hintbar", kBindings1, 2, kBindings2, 2, 0x1000, 0x100000);
    t.Fixed("hint.record", "hintbar", 0x50, "a hint entry's action record (common/hints.h kRecordSize); written in a stack copy, restored");

    // ---- skills ----
    F.treePage = t.Function("fn.SkillTreePage", "skillsPage", kTreePage);
    F.beginLayer = t.Function("fn.BeginLayer", "skills", kBeginLayer);
    F.endLayer = t.Function("fn.EndLayer", "skills", kEndLayer);
    F.pushDepth = t.Function("fn.PushDepth", "skills", kPushDepth);
    F.popDepth = t.Function("fn.PopDepth", "skills", kPopDepth);
    F.named = t.Function("fn.BeginNamedWidget", "skills", kNamed);
    F.menuTab = t.Code1("menu.skillsTab", "skills", kMenuTab, 14, 4, 1, 0x100000);
    F.screenSkillTree = int(t.Enum("screen.SkillTree", "skills", "keen::HudScreenType", "SkillTree"));
    F.screenSkillTreeRespec = int(t.Enum("screen.SkillTreeRespec", "skills", "keen::HudScreenType", "SkillTreeRespec"));
    F.skillTree = t.Field("assets.skillTree", "skills", B, "menu.skilltree");
    const char* T = "keen::FbUiSkillTree";
    F.nodeHighlight = t.Field("skillTree.nodeHighlight", "skills", T, "nodeHighlight");
    F.nodeRoot = t.Field("skillTree.nodes.root", "skills", T, "nodes.root");
    F.nodeSimple = t.Field("skillTree.nodes.simpleAttribute", "skills", T, "nodes.simpleAttribute");
    F.nodeActive = t.Field("skillTree.nodes.activeSkill", "skills", T, "nodes.activeSkill");
    F.nodePassive = t.Field("skillTree.nodes.passiveSkill", "skills", T, "nodes.passiveSkill");
    F.classHints = t.Field("skillTree.classHints", "skills", T, "classHints");
    F.hintSize = t.Size("UiSkillTreeClassHint.size", "skills", "keen::UiSkillTreeClassHint");
    F.hintDegrees = t.Field("UiSkillTreeClassHint.directionDegrees", "skills", "keen::UiSkillTreeClassHint", "directionDegrees");
    t.Fixed("skills.uiState", "skills", 0x18, "the UI state map's internals (skills.cpp); guarded by hash and size checks");
    F.treeRecords = t.Code1("skills.records", "skillsAll", kTreeRecords, 3, 4, 0x1000, 0x100000);
    F.recordBits = t.Code1("skills.recordBits", "skillsAll", kRecordMap, 3, 1, 1, 0x7f);
    F.recordSlots = t.Code1("skills.recordSlots", "skillsAll", kRecordMap, 15, 1, 1, 0x7f);
    F.recordValues = t.Code1("skills.recordValues", "skillsAll", kRecordValues, 3, 1, 1, 0x7f);
    F.recordStride = t.Code1("skills.recordSize", "skillsAll", kRecordValues, 12, 1, 0x20, 0x7f);

    // ---- recipes ----
    F.recipeSize = t.Size("RecipeInfo.size", "recipes", "keen::RecipeInfo");
    F.recipeId = t.Field("RecipeInfo.recipeId", "recipes", "keen::RecipeInfo", "recipeId");
    F.recipeWorkshop = t.Field("RecipeInfo.workshopId", "recipes", "keen::RecipeInfo", "workshopId");
    F.recipeInputs = t.Field("RecipeInfo.input", "recipes", "keen::RecipeInfo", "input");
    F.recipeOutputs = t.Field("RecipeInfo.output", "recipes", "keen::RecipeInfo", "output");
    F.recipeDebugName = t.Field("RecipeInfo.debugName", "recipes", "keen::RecipeInfo", "debugName");
    F.stackSize = t.Size("RecipeInputResource.size", "recipes", "keen::RecipeInputResource");
    F.stackItem = t.Field("RecipeItemStackResource.item", "recipes", "keen::RecipeItemStackResource", "item");
    F.outputSize = t.Size("RecipeItemStackResource.size", "recipes", "keen::RecipeItemStackResource");

    // ---- the 3D glow ----
    F.next = t.Function("fn.ComponentNext", "native", kNext);
    F.setter = t.Function("fn.SetRenderFlags", "native", kSetter);
    F.instance = t.Function("fn.RenderInstance", "native", kInstance);
    F.colour = t.Function("fn.ColourConvert", "native", kColour);
    F.palette1 = t.Function("native.palette1", "native", kPalette1);
    F.palette2 = t.Function("native.palette2", "native", kPalette2);
    t.Check("native.palette1", F.palette1 && t.CallTarget(F.palette1 + 3) == F.colour, "the palette call does not convert colours");
    t.Check("native.palette2", F.palette2 && t.CallTarget(F.palette2 + 3) == F.colour, "the palette call does not convert colours");
    F.create = t.Function("fn.CreateInstance", "native", kCreate);
    F.transform = t.Function("fn.SetTransform", "native", kTransform);
    F.remove = t.Function("fn.DeleteInstance", "native", kDelete);
    F.sdfDelete = t.Function("fn.SdfDelete", "staging", kSdfDelete);
    F.bind = t.Function("fn.Bind", "native", kBind);
    F.upload = t.Function("fn.Upload", "native", kUpload);
    F.stage = t.Function("native.stagingCall", "staging", kStage);
    t.Fixed("native.renderer", "native", 0x78, "render instance fields +0x78, +0x108, +0x130; the render systems are found by name at run time "
                                               "and their counts checked");

    // ---- an enemy after you ----
    F.componentById = t.Function("fn.ComponentById", "fight", kComponentById);
    F.clientStorage = t.Code("client.storage", "fight", kStorage1, 3, kStorage2, 3, 0x40, 0x10000);
    F.actorState = t.Field("BaseActor.currentState", "fight", "keen::ecs::BaseActor", "currentState");
    F.stateHasAggro = t.Enum("StateFlag.HasAggro", "fight", "keen::actor::StateFlag", "HasAggro");
    F.stateInCombat = t.Enum("StateFlag.InCombat", "fight", "keen::actor::StateFlag", "InCombat");
    t.Check("StateFlag.HasAggro", F.stateHasAggro < 64, "not a bit of the state mask");
    t.Check("StateFlag.InCombat", F.stateInCombat < 64, "not a bit of the state mask");

    F.search = t.On("search");
    t.Requires("keys", "search");
    F.keys = t.On("keys");
    t.Requires("chest", "search");
    F.chest = t.On("chest");
    t.Requires("icons", "search");
    F.icons = t.On("icons");
    t.Requires("slots", "search");
    F.slots = t.On("slots");
    t.Requires("crafting", "search");
    F.crafting = t.On("crafting");
    t.Requires("hint", "search");
    F.hintLine = t.On("hint");
    t.Requires("tab", "search");
    F.tabFill = t.On("tab");
    t.Requires("hintbar", "search");
    F.hintBar_ = t.On("hintbar");
    t.Requires("skills", "search");
    F.skills = t.On("skills");
    t.Requires("skillsPage", "skills");
    F.skillsPage = t.On("skillsPage");
    t.Requires("skillsAll", "skills");
    F.skillsAll = t.On("skillsAll");
    t.Requires("recipes", "search");
    F.recipes = t.On("recipes");
    t.Requires("native", "search");
    F.native = t.On("native");
    t.Requires("staging", "native");
    F.staging = t.On("staging");
    F.words = t.On("words");
    t.Requires("markers", "search");
    F.markers = t.On("markers");
    t.Requires("fight", "search");
    F.fight = t.On("fight");
}

} // namespace find_layout

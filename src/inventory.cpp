#include "hotapi.h"
// Client inventory reader.
//
// 1409bab60 ViewInit(iter, view, size): every ECS system calls it at the start of its
//           frame; *( *iter + 0x30) is that system's entity registry. Hooked to collect the
//           registries without scanning memory; the client's is the one that knows both the
//           local player and the base's chests.
// 1409a58c0 GetEntity(iter, id) -> entity record; record + 0x18 -> archetype, whose first
//           640 bits say which component types the entity has.
// 1409a5e20 GetEntityComponent(out, registry, &typeIndex, entity) -> component data.
// 140e7a870 ItemInfoLookup(itemId, itemDb) -> ItemInfo. Hooked to learn itemDb from the
//           game's own calls (the HUD looks items up all the time).
//
// Component type indices, measured in game (build 1269579): an inventory page entity has
// exactly one type below 640, Inventory = 283 (8 x {itemId, count, pide}). InventorySetup (286
// in that build: 16 link ids, then 16 InventoryCategory bytes) is detected at runtime as the
// chest type whose link ids are non-player entities that have an Inventory.
#include <windows.h>
#include <intrin.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#include <unordered_map>
#include <vector>
#include "inventory.h"
#include "log.h"
#include "layout_table.h"
#include "scan.h"
#include "setup_match.h"

namespace inv {
namespace {

using GetEntityFn = uint8_t* (*)(void* iter, uint32_t entityId);
using ViewInitFn = void (*)(void* iter, void* view, uint32_t size);
using GetEntityComponentFn = void** (*)(void* out16, void* registry, void* accessor, uint32_t entityId);
using ItemInfoLookupFn = uint8_t* (*)(uint32_t itemId, void* itemDb);

ViewInitFn g_originalViewInit = nullptr;
ItemInfoLookupFn g_originalItemLookup = nullptr;
GetEntityFn getEntity = nullptr;
GetEntityComponentFn getEntityComponent = nullptr;

constexpr int kComponentBits = 640;
constexpr uint32_t kFirstNonPlayerId = 0x400; // player entities use ids 1..0x3ff
constexpr uint16_t kDefaultInventory = 283;
uint16_t g_typeInventory = kDefaultInventory; // detected on your own pages (DetectInventoryType)
uint16_t g_typeSetup = 0;  // detected
bool g_setupFromYou = false; // ...on your own character (DetectSetupType), the surer way
uint16_t g_typeHotbar = 0; // detected: player component with the hotbar page ids at +0xa0/+0xa4
// Detected: the component whose 8 bytes are a custom string id (CustomPlayerString). Like every
// type number, it differs between worlds, so it is forgotten with the registry.
uint16_t g_typeCustomName = 0;
uint16_t g_typeItemState = 0; // detected: the component of a stack's pide entity holding the item id at +8
// Detected: the component of an NPC or crafting station that names its workshop (16 bytes, the
// workshop id at + 0xc), like the type numbers forgotten with the registry.
uint16_t g_typeWorkshop = 0;
constexpr size_t kWorkshopId = 0xc;
// Position: int64 x, y, z with 32 fraction bits; 133 in build 1269579, but other mods' components
// shift the numbers (EML Tweaks put InventorySetup at 133), so it is detected on your own entity
// (DetectPosition). Both types go back to their defaults with the registry.
constexpr uint16_t kDefaultPosition = 133;
uint16_t g_typePosition = kDefaultPosition;
bool g_positionFound = false;
constexpr size_t kHotbarPageA = 0xa0;
constexpr size_t kHotbarPageB = 0xa4;

size_t kItemCategory = 0xcc;
size_t kItemWeaponType = 0xd0;
size_t kItemAmmoType = 0xcd;
size_t kItemMaxStack = 0x14;
size_t kItemDebugName = 0x820;
// Field offsets from the game's own type reflection (reflect.h); the literals are the build of 2026-11-04.
void ReadLayoutInner()
{
    using find_layout::F; // from the layout table (layout_table.cpp); the search is off when one is missing
    kItemCategory = F.itemCategory;
    kItemWeaponType = F.itemWeaponType;
    kItemAmmoType = F.itemAmmoType;
    kItemMaxStack = F.itemMaxStack;
    kItemDebugName = F.itemDebugName;
}

constexpr uint8_t kCategoryWeapons = 2;

constexpr int kMaxRegistries = 16;
std::atomic<void*> g_seen[kMaxRegistries];
constexpr int kMaxItemDbs = 8;
std::atomic<void*> g_itemDbs[kMaxItemDbs]; // every database the game looked items up in
void* g_registry = nullptr;

// The game's own G38Knowledge (what the player has unlocked) and g38_items::RecipeRegistry: global ECS resources, kept
// as pointers in the state of every system that reads them (state + 0x4c0, in the order of the system's definition;
// count at state + 0x7a8). Read from the systems hooked here, so Find needn't search the game's memory for either
// (re/atlas/knowledge-and-recipes.md, 2026-11-25).
struct ResourceSlot { int index = -1, count = 0; };
ResourceSlot g_knowledgeSlots[2], g_recipeSlot; // G38Knowledge in client_cursor and unlocked_recipes_ui; the registry in the latter
std::atomic<void*> g_knowledge{nullptr}, g_recipeRegistry{nullptr};
constexpr size_t kStateResources = 0x4c0, kStateResourceCount = 0x7a8;

void CaptureResources(void* iter)
{
    __try {
        uint8_t* state = *static_cast<uint8_t**>(iter);
        if (!state)
            return;
        const int n = state[kStateResourceCount];
        for (const ResourceSlot& slot : g_knowledgeSlots)
            if (slot.index >= 0 && slot.count == n)
                if (void* p = *reinterpret_cast<void**>(state + kStateResources + 8 * slot.index))
                    g_knowledge.store(p, std::memory_order_relaxed);
        if (g_recipeSlot.index >= 0 && g_recipeSlot.count == n)
            if (void* p = *reinterpret_cast<void**>(state + kStateResources + 8 * g_recipeSlot.index))
                g_recipeRegistry.store(p, std::memory_order_relaxed);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void ViewInitHookBody(void* iter, void* view, uint32_t size);
void ViewInitHook(void* iter, void* view, uint32_t size)
{
    hot::Lease lease;
    if (!lease) return g_originalViewInit(iter, view, size);
    ViewInitHookBody(iter, view, size);
}
void ViewInitHookBody(void* iter, void* view, uint32_t size)
{
    { // Keep learning registries: inventories and rendered models live in different ones.
        void* reg = nullptr;
        __try {
            reg = *reinterpret_cast<void**>(*static_cast<uint8_t**>(iter) + 0x30);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            reg = nullptr;
        }
        for (auto& slot : g_seen) {
            if (!reg)
                break;
            void* cur = slot.load(std::memory_order_relaxed);
            if (cur == reg)
                break;
            if (!cur) {
                void* expected = nullptr;
                if (slot.compare_exchange_strong(expected, reg) || expected == reg)
                    break;
            }
        }
    }
    g_originalViewInit(iter, view, size);
    CaptureResources(iter);
}

uint8_t* ItemLookupHookBody(uint32_t itemId, void* itemDb);
uint8_t* ItemLookupHook(uint32_t itemId, void* itemDb)
{
    hot::Lease lease;
    if (!lease) return g_originalItemLookup(itemId, itemDb);
    return ItemLookupHookBody(itemId, itemDb);
}
uint8_t* ItemLookupHookBody(uint32_t itemId, void* itemDb)
{
    uint8_t* info = g_originalItemLookup(itemId, itemDb);
    if (info && itemDb) {
        for (auto& slot : g_itemDbs) {
            void* cur = slot.load(std::memory_order_relaxed);
            if (cur == itemDb)
                break;
            if (!cur) {
                void* expected = nullptr;
                if (slot.compare_exchange_strong(expected, itemDb) || expected == itemDb)
                    break;
            }
        }
    }
    return info;
}

// ItemInfoLookup starts with "mov [rsp+8], ecx; sub rsp, 28h; test ecx, ecx; jz short X": the
// short jump is relocated by hand into the trampoline.
void* HookItemLookup(uint8_t* fn)
{
    uint8_t original[12]; hot::Read(fn, original, 12);
    static const uint8_t expected[] = {0x89,0x4c,0x24,0x08,0x48,0x83,0xec,0x28,0x85,0xc9,0x74};
    if (memcmp(original, expected, sizeof(expected))) return nullptr;
    uint8_t code[40]{}; memcpy(code,original,10);
    code[10]=0x74;code[11]=14;
    auto jump=[](uint8_t* at,const void* to){at[0]=0xff;at[1]=0x25;memset(at+2,0,4);memcpy(at+6,&to,8);};
    jump(code+12,fn+12);jump(code+26,fn+12+static_cast<int8_t>(original[11]));
    return InstallHook(fn,reinterpret_cast<void*>(&ItemLookupHook),12,code,sizeof(code));
}

void* Component(void* registry, uint16_t type, uint32_t entity)
{
    void* out[2] = {};
    __try {
        return *getEntityComponent(out, registry, &type, entity);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// Component type bits (below 640) of an entity; returns how many were written.
int EntityTypes(void* registry, uint32_t entity, uint16_t* out, int max)
{
    uint8_t desc[0x40] = {};
    *reinterpret_cast<void**>(desc + 0x30) = registry;
    void* iter[2] = {desc, nullptr};
    int n = 0;
    __try {
        uint8_t* rec = getEntity(iter, entity);
        if (!rec)
            return -1;
        auto* bits = *reinterpret_cast<uint64_t**>(rec + 0x18);
        for (int i = 0; i < kComponentBits && n < max; ++i)
            if (bits[i >> 6] >> (i & 63) & 1)
                out[n++] = static_cast<uint16_t>(i);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
    return n;
}

// A component's first 16 u32 (page links) and the 16 bytes at +64 (their kinds).
bool CopyLinks(const uint32_t* data, uint32_t* ids, uint8_t* kinds)
{
    __try {
        memcpy(ids, data, kMaxPages * sizeof(uint32_t));
        memcpy(kinds, reinterpret_cast<const uint8_t*>(data) + 64, kMaxPages);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}
static_assert(kMaxPages == detail::kSetupPages && kFirstNonPlayerId == detail::kFirstPageEntity);

// Of the entity's types, the one that reads as an InventorySetup with the most pages that have an Inventory
// (setup_match.h). With player, only a type linking that character as its own equipment page counts.
uint16_t BestSetupType(void* registry, uint32_t entity, bool player)
{
    uint16_t types[kComponentBits];
    int n = EntityTypes(registry, entity, types, kComponentBits);
    uint16_t best = 0;
    int bestScore = 0;
    for (int i = 0; i < n; ++i) {
        auto* data = static_cast<uint32_t*>(Component(registry, types[i], entity));
        uint32_t ids[kMaxPages] = {};
        uint8_t kinds[kMaxPages] = {};
        if (!data || !CopyLinks(data, ids, kinds))
            continue;
        if (player && !detail::LinksOwnEquipment(ids, kinds, entity))
            continue;
        // The entity's own page counts: a one-page chest's setup links only to itself.
        int score = detail::SetupScore(ids, kinds, [&](uint32_t id) { return Component(registry, g_typeInventory, id) != nullptr; });
        if (score > bestScore) {
            bestScore = score;
            best = types[i];
        }
    }
    return best;
}

bool HasType(void* registry, uint32_t entity, uint16_t type)
{
    uint16_t types[kComponentBits];
    int n = EntityTypes(registry, entity, types, kComponentBits);
    return n > 0 && std::find(types, types + n, type) != types + n;
}

// The InventorySetup type: told on your own character when it can be, as long as the probe (a chest) has it too;
// else on the probe. Told on a chest alone, Position passed for it in bases with x or z between 1024 and 1535 (a
// one-page chest scores 1, and so did its coordinates), and Find then read only the first 8 slots of every chest
// (Indiscriminate, 2026-12-24).
uint16_t DetectSetupType(void* registry, uint32_t playerId, uint32_t probe, bool& fromYou)
{
    uint16_t type = BestSetupType(registry, playerId, true);
    fromYou = type && HasType(registry, probe, type);
    return fromYou ? type : BestSetupType(registry, probe, probe == playerId);
}

// How much a component looks like a page's Inventory: 8 stacks {item id, count, ...}, each empty
// or a known item with a count it can stack to. -1: it can't be one; else the items in it.
int StacksScore(const uint8_t* data)
{
    Stack slots[kSlotsPerPage];
    __try {
        memcpy(slots, data, sizeof(slots));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
    int items = 0;
    for (const Stack& st : slots) {
        if (!st.count)
            continue;
        ItemDesc d = Describe(st.itemId);
        if (!d.known || !d.maxStack || st.count > d.maxStack)
            return -1;
        ++items;
    }
    return items;
}

// The Inventory type, from your own pages (they hold items, unlike a new chest's): every
// component of yours linking pages (a valid kind at +64), and on each linked page the component
// that reads as item stacks. False (the old type kept) when nothing in your pages is known yet.
bool DetectInventoryType(void* registry, uint32_t playerId)
{
    uint16_t types[kComponentBits];
    int n = EntityTypes(registry, playerId, types, kComponentBits);
    static int score[kComponentBits];
    memset(score, 0, sizeof(score));
    for (int i = 0; i < n; ++i) {
        auto* links = static_cast<uint32_t*>(Component(registry, types[i], playerId));
        if (!links)
            continue;
        uint32_t ids[kMaxPages] = {};
        uint8_t kinds[kMaxPages] = {};
        if (!CopyLinks(links, ids, kinds))
            continue;
        for (int k = 0; k < kMaxPages; ++k) {
            if (!ids[k] || kinds[k] < 1 || kinds[k] > 5)
                continue;
            uint16_t pageTypes[kComponentBits];
            int m = EntityTypes(registry, ids[k], pageTypes, kComponentBits);
            for (int j = 0; j < m; ++j)
                if (auto* data = static_cast<uint8_t*>(Component(registry, pageTypes[j], ids[k]))) {
                    int s = StacksScore(data);
                    if (s > 0)
                        score[pageTypes[j]] += s;
                }
        }
    }
    int best = -1;
    for (int type = 0; type < kComponentBits; ++type)
        if (score[type] && (best < 0 || score[type] > score[best]))
            best = type;
    if (best < 0)
        return false;
    if (best != g_typeInventory)
        Log("Inventory type %d (not %u)", best, g_typeInventory);
    g_typeInventory = static_cast<uint16_t>(best);
    return true;
}

// Whether the entity's component of this type holds pos (meters, within 2 m).
bool HoldsPosition(uint16_t type, uint32_t entity, const float pos[3])
{
    auto* p = static_cast<int64_t*>(Component(g_registry, type, entity));
    if (!p)
        return false;
    int64_t v[3];
    __try {
        memcpy(v, p, sizeof(v));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    for (int i = 0; i < 3; ++i)
        if (std::fabs(static_cast<double>(v[i]) / 4294967296.0 - pos[i]) > 2.0)
            return false;
    return true;
}

uint8_t* LookupItemIn(uint32_t itemId, void* db)
{
    __try {
        return g_originalItemLookup(itemId, db);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

uint8_t* LookupItem(uint32_t itemId)
{
    if (!itemId)
        return nullptr;
    for (auto& slot : g_itemDbs) {
        void* db = slot.load();
        if (!db)
            break;
        if (uint8_t* info = LookupItemIn(itemId, db))
            return info;
    }
    return nullptr;
}

int ItemDbCount()
{
    int n = 0;
    for (auto& slot : g_itemDbs)
        n += slot.load() ? 1 : 0;
    return n;
}

bool ReadPage(uint32_t entity, PageKind kind, Page& out)
{
    auto* data = static_cast<uint8_t*>(Component(g_registry, g_typeInventory, entity));
    if (!data)
        return false;
    out.entity = entity;
    out.kind = kind;
    __try {
        memcpy(out.slots, data, sizeof(out.slots));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    // An emptied slot keeps its old item id with count 0: it is empty.
    for (auto& st : out.slots)
        if (!st.count)
            st = {};
    return true;
}


// A function from the layout table (missing ones are logged there).
template <class T> bool Find(T& out, uint8_t* found)
{
    out = reinterpret_cast<T>(found);
    return out != nullptr;
}

void HexLine(const uint8_t* p, int len, char* out)
{
    for (int i = 0; i < len; ++i)
        wsprintfA(out + i * 3, "%02X ", p[i]);
}

// Raw component data of one entity: every type below 640 with its first bytes.
void DumpEntity(void* registry, uint32_t entity, const char* label, int bytes)
{
    uint16_t types[kComponentBits];
    int n = EntityTypes(registry, entity, types, kComponentBits);
    if (n < 0) {
        Log("  %s %u: unknown", label, entity);
        return;
    }
    Log("  %s %u: %d types", label, entity, n);
    for (int i = 0; i < n; ++i) {
        auto* data = static_cast<uint8_t*>(Component(registry, types[i], entity));
        char hex[128 * 3 + 1] = "";
        __try {
            if (data)
                HexLine(data, bytes, hex);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            lstrcpyA(hex, "(unreadable)");
        }
        Log("    type %u: %s", types[i], data ? hex : "(no data)");
    }
}

} // namespace

void ReadLayout() { ReadLayoutInner(); }


bool Init()
{
    uint8_t* viewInit;
    uint8_t* itemLookup;
    bool ok = true;
    // Both hooked functions may already carry Quick Deposit's 12-byte jump: they are found by
    // the code that follows their first 12 bytes and hooked in a chain with it.
    // From the layout table: ViewInit by the code after its first 12 bytes, the item lookup by the code after its
    // first 16 (Quick Deposit's 12-byte jump or Creative Mode's 14-byte one may be there already).
    using find_layout::F;
    ok &= Find(viewInit, F.viewInit);
    ok &= Find(getEntityComponent, F.getEntityComponent);
    ok &= Find(getEntity, F.getEntity);
    ok &= Find(itemLookup, F.itemLookup);
    if (!ok)
        return false;
    static const uint8_t viewInitPrologue[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55};
    if (!IsHookPatch(viewInit) && !hot::Equal(viewInit, viewInitPrologue, sizeof(viewInitPrologue))) {
        Log("ViewInit: unexpected start");
        return false;
    }
    bool chained = IsHookPatch(itemLookup);
    if (IsHookPatch(itemLookup))
        g_originalItemLookup = static_cast<ItemInfoLookupFn>(InstallHookChained(itemLookup, reinterpret_cast<void*>(&ItemLookupHook)));
    else
        g_originalItemLookup = static_cast<ItemInfoLookupFn>(HookItemLookup(itemLookup));
    // ViewInit itself stays as it is (XHL's Area Harvest disassembles it and backs out when it
    // starts with a hook): only these client systems' calls to it go through ViewInitHook. Each
    // works on the local player's or the chests' inventories, so its registry is one Find needs.
    // unlocked_recipes_ui is there for the two resources it reads (above), not for its registry.
    static const char* const systems[] = {"client_cursor", "setup_actionbar", "local_player_ui_render_setup",
                                          "render_collection_models", "inventory_setup", "inventory_setup_init",
                                          "unlocked_recipes_ui"};
    int calls, found;
    g_originalViewInit = static_cast<ViewInitFn>(RedirectSystemCalls(viewInit, systems, 7, reinterpret_cast<void*>(&ViewInitHook), calls, found));
    Log("inventory hooks %s; ViewInit: %d calls redirected from %d of 7 systems", chained ? "chained with another mod's (Quick Deposit, Creative Mode)" : "installed", g_originalViewInit ? calls : 0, found);
    SystemResourceIndex("client_cursor", "G38Knowledge", g_knowledgeSlots[0].index, g_knowledgeSlots[0].count);
    SystemResourceIndex("unlocked_recipes_ui", "G38Knowledge", g_knowledgeSlots[1].index, g_knowledgeSlots[1].count);
    SystemResourceIndex("unlocked_recipes_ui", "g38_items::RecipeRegistry", g_recipeSlot.index, g_recipeSlot.count);
    Log("resources: the player's knowledge is entry %d of %d (client_cursor) and %d of %d (unlocked_recipes_ui), the recipe registry %d of %d",
        g_knowledgeSlots[0].index, g_knowledgeSlots[0].count, g_knowledgeSlots[1].index, g_knowledgeSlots[1].count,
        g_recipeSlot.index, g_recipeSlot.count);
    if (!g_originalItemLookup || !g_originalViewInit) {
        Log("inventory hooks failed");
        return false;
    }
    return true;
}

void Forget()
{
    g_registry = nullptr;
    g_typeSetup = 0;
    g_setupFromYou = false;
    g_typeInventory = kDefaultInventory; // types are numbered per session
    g_typePosition = kDefaultPosition;
    g_positionFound = false;
    g_typeHotbar = 0;
    g_typeCustomName = 0;
    g_typeItemState = 0;
    g_typeWorkshop = 0;
    for (auto& slot : g_seen)
        slot.store(nullptr);
}

void ForgetOnWorldChange(void* world)
{
    static void* last = nullptr;
    if (world == last)
        return;
    if (last && g_registry) {
        Forget();
        Log("another world: client registry forgotten");
    }
    last = world;
}

bool Ready(uint32_t playerId, const uint32_t* probes, int probeCount)
{
    if (g_registry && g_typeSetup) {
        uint16_t tmp[1];
        if (EntityTypes(g_registry, playerId, tmp, 1) >= 0) {
            // Told on a chest because your character's pages weren't there yet: ask your character again.
            if (!g_setupFromYou && probeCount > 0) {
                DetectInventoryType(g_registry, playerId);
                bool fromYou = false;
                uint16_t setup = DetectSetupType(g_registry, playerId, probes[0], fromYou);
                if (fromYou) {
                    if (setup != g_typeSetup)
                        Log("InventorySetup type %u (not %u), told on your character", setup, g_typeSetup);
                    g_typeSetup = setup;
                    g_setupFromYou = true;
                }
            }
            return true;
        }
        Log("client registry no longer knows you (another world?) - looking again");
        g_registry = nullptr;
        g_typeSetup = 0;
        g_setupFromYou = false;
        g_typeHotbar = 0;
        g_typeCustomName = 0;
        g_typeItemState = 0;
        g_typeInventory = kDefaultInventory;
        g_typePosition = kDefaultPosition;
        g_positionFound = false;
    }
    // Any chest of the base the client knows tells the registries apart (the first may be too far
    // away to be loaded); without one, your own pages: only the client registry holds their
    // inventories.
    int seen = 0;
    for (int p = 0; p <= probeCount; ++p) {
        uint32_t probe = p < probeCount ? probes[p] : playerId;
        seen = 0;
        for (auto& slot : g_seen) {
            void* reg = slot.load();
            if (!reg)
                continue;
            ++seen;
            uint16_t tmp[1];
            if (EntityTypes(reg, playerId, tmp, 1) < 0 || EntityTypes(reg, probe, tmp, 1) < 0)
                continue;
            DetectInventoryType(reg, playerId); // before the setup type, which checks for Inventory
            bool fromYou = false;
            uint16_t setup = DetectSetupType(reg, playerId, probe, fromYou);
            if (!setup)
                continue;
            g_registry = reg;
            g_typeSetup = setup;
            g_setupFromYou = fromYou;
            Log("client registry %p (of %d seen) by %s %u, InventorySetup type %u (told on %s), %d item databases", reg, seen,
                p < probeCount ? "chest" : "your own pages", probe, setup, fromYou ? "your character" : "the chest", ItemDbCount());
            return true;
        }
    }
    Log("client registry not identified (%d registries seen, %d chests tried, %d item databases)", seen, probeCount,
        ItemDbCount());
    return false;
}

bool ReadOwner(uint32_t entity, Owner& out)
{
    out.entity = entity;
    out.pageCount = 0;
    if (!g_registry || !g_typeSetup)
        return false;
    uint32_t links[kMaxPages] = {};
    uint8_t kinds[kMaxPages] = {};
    auto* setup = static_cast<uint8_t*>(Component(g_registry, g_typeSetup, entity));
    if (setup) {
        __try {
            memcpy(links, setup, sizeof(links));
            memcpy(kinds, setup + 64, sizeof(kinds));
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            memset(links, 0, sizeof(links));
        }
    }
    // The owner's own 8 slots: their kind is the one of the setup link pointing at the owner
    // itself (a player's own page holds equipped items). Without such a link they are
    // generic storage (a chest without a setup).
    PageKind selfKind = setup ? PageKind::Invalid : PageKind::Generic;
    for (int i = 0; i < kMaxPages; ++i)
        if (links[i] == entity)
            selfKind = static_cast<PageKind>(kinds[i]);
    if (ReadPage(entity, selfKind, out.pages[out.pageCount]))
        ++out.pageCount;
    for (int i = 0; i < kMaxPages; ++i)
        if (links[i] && links[i] != entity && ReadPage(links[i], static_cast<PageKind>(kinds[i]), out.pages[out.pageCount]))
            ++out.pageCount;
    return out.pageCount > 0;
}

bool IsHotbarPage(const Owner& player, uint32_t pageEntity)
{
    if (!g_registry)
        return true;
    if (!g_typeHotbar) {
        // The player component whose +0xa0 or +0xa4 holds one of the player's own page ids.
        uint16_t types[kComponentBits];
        int n = EntityTypes(g_registry, player.entity, types, kComponentBits);
        for (int i = 0; i < n && !g_typeHotbar; ++i) {
            if (types[i] == g_typeSetup || types[i] == g_typeInventory)
                continue;
            auto* data = static_cast<uint8_t*>(Component(g_registry, types[i], player.entity));
            if (!data)
                continue;
            uint32_t a = 0, b = 0;
            __try {
                a = *reinterpret_cast<uint32_t*>(data + kHotbarPageA);
                b = *reinterpret_cast<uint32_t*>(data + kHotbarPageB);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                continue;
            }
            for (int p = 0; p < player.pageCount; ++p) {
                uint32_t id = player.pages[p].entity;
                if (id != player.entity && (id == a || id == b)) {
                    g_typeHotbar = types[i];
                    Log("hotbar: player type %u lists pages %u and %u", types[i], a, b);
                    break;
                }
            }
        }
        if (!g_typeHotbar) {
            Log("hotbar: not found - tier 2 treats all pages as hotbar and moves nothing");
            return true;
        }
    }
    auto* data = static_cast<uint8_t*>(Component(g_registry, g_typeHotbar, player.entity));
    if (!data)
        return true;
    __try {
        return pageEntity == *reinterpret_cast<uint32_t*>(data + kHotbarPageA) ||
               pageEntity == *reinterpret_cast<uint32_t*>(data + kHotbarPageB);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}


int WalkEntities(void* registry, const uint16_t* need, int needCount, const float lo[3], const float hi[3],
                 uint32_t* out, int max, int& scanned)
{
    // Entity table (see 1409a8070): map at registry + 0x148 with capacity at +0x10, occupancy
    // bits at +0x08, entity ids at +0x28; records at registry + 0x188, same slot index.
    auto* reg = static_cast<uint8_t*>(registry);
    uint8_t* map = reg + 0x148;
    int n = 0;
    scanned = 0;
    __try {
        uint64_t capacity = *reinterpret_cast<uint64_t*>(map + 0x10);
        auto* used = *reinterpret_cast<uint64_t**>(map + 0x08);
        auto* ids = *reinterpret_cast<uint32_t**>(map + 0x28);
        auto* records = *reinterpret_cast<uint8_t***>(reg + 0x188);
        if (capacity > (1u << 22))
            return 0;
        for (uint64_t i = 0; i < capacity && n < max; ++i) {
            if (!(used[i >> 6] >> (i & 63) & 1))
                continue;
            uint8_t* rec = records[i];
            uint32_t id = ids[i];
            if (!rec || id < kFirstNonPlayerId)
                continue;
            ++scanned;
            auto* bits = *reinterpret_cast<uint64_t**>(rec + 0x18);
            bool all = true;
            for (int k = 0; k < needCount && all; ++k)
                all = bits[need[k] >> 6] >> (need[k] & 63) & 1;
            if (!all)
                continue;
            auto* pos = static_cast<int64_t*>(Component(registry, g_typePosition, id));
            if (!pos)
                continue;
            float p[3] = {pos[0] / 4294967296.0f, pos[1] / 4294967296.0f, pos[2] / 4294967296.0f};
            if (p[0] < lo[0] || p[0] >= hi[0] || p[1] < lo[1] || p[1] >= hi[1] || p[2] < lo[2] || p[2] >= hi[2])
                continue;
            out[n++] = id;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log("containers: entity table walk failed");
    }
    return n;
}

int FindContainers(const float lo[3], const float hi[3], uint32_t* out, int max)
{
    if (!g_registry || !g_typeSetup)
        return 0;
    const uint16_t need[] = {g_typeSetup, g_typePosition};
    int scanned = 0;
    int n = WalkEntities(g_registry, need, 2, lo, hi, out, max, scanned);
    static int lastN = -1; // log changes only
    if (n != lastN)
        Log("containers: %d in the base (%d entities checked)", n, scanned);
    lastN = n;
    return n;
}

int FindPlainChests(const float lo[3], const float hi[3], uint32_t* out, int max)
{
    // Every inventory owner in the box whose pages are all storage: equipment, customization or
    // currency pages mean a player, an NPC or a mannequin. (Component type numbers change between
    // game sessions, so chests are not matched by their component types.)
    std::vector<uint32_t> found(8192); // every container of a big base (512 stopped short)
    int nf = FindContainers(lo, hi, found.data(), static_cast<int>(found.size()));
    int n = 0;
    for (int i = 0; i < nf && n < max; ++i) {
        Owner o;
        if (!ReadOwner(found[i], o))
            continue;
        bool storage = true;
        for (int p = 0; p < o.pageCount && storage; ++p)
            storage = o.pages[p].kind != PageKind::Equipment && o.pages[p].kind != PageKind::Customization &&
                      o.pages[p].kind != PageKind::Currency;
        if (storage)
            out[n++] = found[i];
    }
    static int lastN = -1;
    if (n != lastN)
        Log("containers: %d storage chests in a base that lists none (%d inventories)", n, nf);
    lastN = n;
    return n;
}

int FindStations(const float lo[3], const float hi[3], const uint32_t* chests, int chestCount, uint32_t* out, int max)
{
    // Crafting stations hold their input and output in two or more storage pages (the first is the
    // station itself). Planted bushes keep their fruit in a single page of their own; equipment,
    // customization or currency pages mean an NPC, a mannequin or a player.
    std::vector<uint32_t> found(8192); // every container of a big base (512 stopped short)
    int nf = FindContainers(lo, hi, found.data(), static_cast<int>(found.size()));
    int n = 0;
    for (int i = 0; i < nf && n < max; ++i) {
        if (std::find(chests, chests + chestCount, found[i]) != chests + chestCount)
            continue;
        Owner o;
        if (!ReadOwner(found[i], o) || o.pageCount < 2)
            continue;
        bool storage = true;
        for (int p = 0; p < o.pageCount && storage; ++p)
            storage = o.pages[p].kind != PageKind::Equipment && o.pages[p].kind != PageKind::Customization &&
                      o.pages[p].kind != PageKind::Currency;
        if (storage)
            out[n++] = found[i];
    }
    static int lastN = -1;
    if (n != lastN)
        Log("containers: %d crafting stations searched too", n);
    lastN = n;
    return n;
}

int FindPlaced(const float lo[3], const float hi[3], Placed* out, int max)
{
    if (!g_registry || max <= 0)
        return 0;
    const uint16_t need[] = {g_typePosition};
    std::vector<uint32_t> ids(32768);
    int scanned = 0;
    int n = WalkEntities(g_registry, need, 1, lo, hi, ids.data(), static_cast<int>(ids.size()), scanned);
    auto templateOf = [](uint8_t* rec, uint8_t* guid) -> bool {
        __try {
            auto* from = *reinterpret_cast<uint8_t**>(rec + 0x28);
            if (!from)
                return false;
            memcpy(guid, from, 16);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
    };
    int found = 0;
    for (int i = 0; i < n && found < max; ++i) {
        uint8_t* rec = Record(g_registry, ids[i]);
        if (rec && templateOf(rec, out[found].guid)) {
            out[found].entity = ids[i];
            ++found;
        }
    }
    return found;
}

int FindCrafters(const float lo[3], const float hi[3], bool (*isWorkshop)(uint32_t), Crafter* out, int max)
{
    if (!g_registry || !isWorkshop || max <= 0)
        return 0;
    const uint16_t need[] = {g_typePosition};
    std::vector<uint32_t> ids(32768);
    int scanned = 0;
    int n = WalkEntities(g_registry, need, 1, lo, hi, ids.data(), static_cast<int>(ids.size()), scanned);
    auto workshopOf = [](uint8_t* data) -> uint32_t {
        uint32_t v[4] = {};
        __try {
            memcpy(v, data, sizeof(v));
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return 0;
        }
        return v[2] == 0 ? v[3] : 0;
    };
    if (!g_typeWorkshop) {
        // The type whose data names a known workshop on the most entities of the base.
        uint16_t votes[kComponentBits] = {};
        for (int i = 0; i < n; ++i) {
            uint16_t types[kComponentBits];
            int t = EntityTypes(g_registry, ids[i], types, kComponentBits);
            for (int k = 0; k < t; ++k)
                if (auto* data = static_cast<uint8_t*>(Component(g_registry, types[k], ids[i])))
                    if (uint32_t w = workshopOf(data); w && isWorkshop(w))
                        ++votes[types[k]];
        }
        int best = 0;
        for (int t = 0; t < kComponentBits; ++t)
            if (votes[t] > votes[best])
                best = t;
        if (!votes[best]) {
            Log("crafters: no NPC or station of this base names a workshop (%d entities)", n);
            return 0;
        }
        g_typeWorkshop = static_cast<uint16_t>(best);
        Log("crafters: workshop type %u (%u entities name one)", g_typeWorkshop, votes[best]);
    }
    int found = 0;
    for (int i = 0; i < n && found < max; ++i) {
        auto* data = static_cast<uint8_t*>(Component(g_registry, g_typeWorkshop, ids[i]));
        uint32_t w = data ? workshopOf(data) : 0;
        if (w && isWorkshop(w))
            out[found++] = {ids[i], w};
    }
    static int lastFound = -1;
    if (found != lastFound)
        Log("crafters: %d NPCs and stations in the base make things", found);
    lastFound = found;
    return found;
}

int KeepStorageChests(const uint32_t* magic, int magicCount, uint32_t* candidates, int n)
{
    // A plain storage chest is a magic chest without the crafting-storage parts: it has the types every magic chest
    // has, less a few (InventoryCraftingStock and its neighbour), and hardly any a magic chest lacks. Crafting
    // stations have parts of their own, and planted bushes can't be named. Type numbers change, so only the sets are
    // compared (as Quick Deposit does): two numbers written in here went stale with the 2026-12-01 game update, and
    // plain chests then counted only as stations, which need two pages or more.
    constexpr int kMaxMissing = 3, kMaxExtra = 1;
    uint64_t required[kComponentBits / 64], known[kComponentBits / 64] = {};
    memset(required, 0xFF, sizeof(required));
    int counted = 0;
    auto typesOf = [](uint32_t entity, uint64_t* have) {
        uint16_t types[kComponentBits];
        int k = EntityTypes(g_registry, entity, types, kComponentBits);
        for (int i = 0; i < k; ++i)
            have[types[i] >> 6] |= 1ull << (types[i] & 63);
        return k;
    };
    for (int m = 0; m < magicCount; ++m) {
        uint64_t have[kComponentBits / 64] = {};
        if (typesOf(magic[m], have) < 0)
            continue;
        for (int w = 0; w < kComponentBits / 64; ++w) {
            required[w] &= have[w];
            known[w] |= have[w];
        }
        ++counted;
    }
    if (!counted)
        return 0;

    int kept = 0, skipped = 0;
    for (int c = 0; c < n; ++c) {
        uint64_t have[kComponentBits / 64] = {};
        const int k = typesOf(candidates[c], have);
        int missing = 0, extra = 0;
        for (int w = 0; w < kComponentBits / 64; ++w) {
            missing += static_cast<int>(__popcnt64(required[w] & ~have[w]));
            extra += static_cast<int>(__popcnt64(have[w] & ~known[w]));
        }
        const bool named = !g_typeCustomName || have[g_typeCustomName >> 6] >> (g_typeCustomName & 63) & 1;
        if (k > 0 && named && missing <= kMaxMissing && extra <= kMaxExtra)
            candidates[kept++] = candidates[c];
        else
            ++skipped;
    }
    static int lastSkipped = -1;
    if (skipped != lastSkipped)
        Log("containers: %d are storage chests, %d are not (stations, plants...)", kept, skipped);
    lastSkipped = skipped;
    return kept;
}

// Component types of an entity below 640, as text, so stations can be told from chests.
void TypeList(uint32_t entity, char* out, int size)
{
    uint16_t types[kComponentBits];
    int n = EntityTypes(g_registry, entity, types, kComponentBits);
    int len = 0;
    out[0] = 0;
    for (int i = 0; i < n && len < size - 8; ++i)
        len += wsprintfA(out + len, "%u ", types[i]);
}

// "Weapon_T1_1H_WandEpic_01_Fire" -> "Wand Epic Fire", "Ring_T1_Ring_of_Mana" -> "Ring of Mana":
// drops the asset group (first token), tier, hand, level and numbering tokens of the internal
// name and splits run-together words.
void PrettyName(const char* raw, char* out, size_t size)
{
    static const char* const groups[] = {"Material", "Weapon", "Food", "Build", "Block", "Ammo", "Consumable",
                                         "Armor", "Tool", "Ring", "Vanity", "Shield", "Blueprint"};
    static const char* const anywhere[] = {"TerrainMaterial", "Voxel", "CRAFTING", "1H", "2H", "raw", "processed", "Loot"};
    char buf[96];
    strncpy_s(buf, raw, _TRUNCATE);
    size_t len = 0;
    out[0] = 0;
    char* ctx = nullptr;
    bool first = true;
    for (char* tok = strtok_s(buf, "_", &ctx); tok; tok = strtok_s(nullptr, "_", &ctx), first = false) {
        bool skip = (tok[0] == 'T' && (isdigit(static_cast<unsigned char>(tok[1])) || tok[1] == 'X')) ||
                    strncmp(tok, "lvl", 3) == 0 || isdigit(static_cast<unsigned char>(tok[0]));
        for (const char* g : groups)
            skip |= first && strcmp(tok, g) == 0;
        for (const char* d : anywhere)
            skip |= strcmp(tok, d) == 0;
        if (skip)
            continue;
        for (const char* c = tok; *c && len + 2 < size; ++c) {
            bool wordStart = c == tok || (isupper(static_cast<unsigned char>(*c)) && islower(static_cast<unsigned char>(c[-1])));
            if (wordStart && len)
                out[len++] = ' ';
            out[len++] = *c;
        }
        out[len] = 0;
    }
    if (!out[0])
        strncpy_s(out, size, raw, _TRUNCATE);
}

uint16_t TypePosition()
{
    return g_typePosition;
}

uint16_t TypeInventory()
{
    return g_typeInventory;
}

// How many non-player entities carry each of the types (one walk of the entity table).
static void CountCarriers(void* registry, const uint16_t* types, int n, int* counts)
{
    auto* reg = static_cast<uint8_t*>(registry);
    uint8_t* map = reg + 0x148;
    __try {
        uint64_t capacity = *reinterpret_cast<uint64_t*>(map + 0x10);
        auto* used = *reinterpret_cast<uint64_t**>(map + 0x08);
        auto* ids = *reinterpret_cast<uint32_t**>(map + 0x28);
        auto* records = *reinterpret_cast<uint8_t***>(reg + 0x188);
        if (capacity > (1u << 22))
            return;
        for (uint64_t i = 0; i < capacity; ++i) {
            if (!(used[i >> 6] >> (i & 63) & 1))
                continue;
            uint8_t* rec = records[i];
            if (!rec || ids[i] < kFirstNonPlayerId)
                continue;
            auto* bits = *reinterpret_cast<uint64_t**>(rec + 0x18);
            for (int k = 0; k < n; ++k)
                counts[k] += bits[types[k] >> 6] >> (types[k] & 63) & 1;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void DetectPosition(uint32_t playerId, const float pos[3])
{
    if (g_positionFound || !g_registry || !playerId)
        return;
    // More than one of your components holds where you stand (one is yours alone), so of those the
    // one most other entities carry: chests, stations and props all have a Position.
    uint16_t types[kComponentBits];
    int n = EntityTypes(g_registry, playerId, types, kComponentBits);
    uint16_t match[kComponentBits];
    int m = 0;
    for (int i = 0; i < n; ++i)
        if (HoldsPosition(types[i], playerId, pos))
            match[m++] = types[i];
    if (!m)
        return; // not where expected yet; the default stays and the next search tries again
    int counts[kComponentBits] = {};
    CountCarriers(g_registry, match, m, counts);
    int best = 0;
    for (int k = 1; k < m; ++k)
        if (counts[k] > counts[best])
            best = k;
    if (!counts[best])
        return;
    if (match[best] != g_typePosition)
        Log("Position type %u (not %u), on %d entities", match[best], g_typePosition, counts[best]);
    g_typePosition = match[best];
    g_positionFound = true;
}

bool Position(uint32_t entity, float out[3])
{
    if (!g_registry)
        return false;
    auto* p = static_cast<int64_t*>(Component(g_registry, g_typePosition, entity));
    if (!p)
        return false;
    __try {
        for (int i = 0; i < 3; ++i)
            out[i] = static_cast<float>(p[i]) / 4294967296.0f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return true;
}

// Custom string store (see 140e54bf0): map at store + 0x190 with occupancy bits at +0x198,
// capacity at +0x1a0, 64-bit ids at +0x1b8 and entry pointers at +0x1d0; an entry holds the
// text pointer at +0x18 and its length at +0x20.
// While an index is built: the custom strings' slots by id, so each chest's name is one lookup, not a walk of the
// whole table (a depot of 1300 chests spent 24 ms walking it).
std::unordered_map<uint64_t, uint64_t> g_nameSlots;
uint8_t* g_nameStore = nullptr;

const uint8_t* FindCustomString(uint8_t* store, uint64_t id, uint32_t* len)
{
    uint64_t capacity = *reinterpret_cast<uint64_t*>(store + 0x1a0);
    auto* used = *reinterpret_cast<uint64_t**>(store + 0x198);
    auto* keys = *reinterpret_cast<uint64_t**>(store + 0x1b8);
    auto* entries = *reinterpret_cast<uint8_t***>(store + 0x1d0);
    if (!id || capacity > 0x10000 || !used || !keys || !entries)
        return nullptr;
    if (store == g_nameStore) {
        auto it = g_nameSlots.find(id);
        if (it == g_nameSlots.end())
            return nullptr;
        uint64_t i = it->second;
        if (i >= capacity || !(used[i >> 6] >> (i & 63) & 1) || keys[i] != id || !entries[i])
            return nullptr; // the table changed under the cache: no name this time
        *len = static_cast<uint32_t>(*reinterpret_cast<uint64_t*>(entries[i] + 0x20));
        return *reinterpret_cast<const uint8_t**>(entries[i] + 0x18);
    }
    for (uint64_t i = 0; i < capacity; ++i) {
        if (!(used[i >> 6] >> (i & 63) & 1) || keys[i] != id || !entries[i])
            continue;
        *len = static_cast<uint32_t>(*reinterpret_cast<uint64_t*>(entries[i] + 0x20));
        return *reinterpret_cast<const uint8_t**>(entries[i] + 0x18);
    }
    return nullptr;
}


bool ItemLevel(const Stack& s, uint8_t& level, uint8_t& rarity)
{
    if (!g_registry || !s.pide || !s.itemId)
        return false;
    if (!g_typeItemState) {
        uint16_t types[kComponentBits];
        int n = EntityTypes(g_registry, s.pide, types, kComponentBits);
        for (int i = 0; i < n && !g_typeItemState; ++i)
            if (auto* d = static_cast<uint8_t*>(Component(g_registry, types[i], s.pide))) {
                uint32_t id = 0;
                __try {
                    id = *reinterpret_cast<uint32_t*>(d + 8);
                } __except (EXCEPTION_EXECUTE_HANDLER) {
                }
                if (id == s.itemId) {
                    g_typeItemState = types[i];
                    Log("item levels: ItemState is type %u", types[i]);
                }
            }
        if (!g_typeItemState)
            return false;
    }
    auto* d = static_cast<uint8_t*>(Component(g_registry, g_typeItemState, s.pide));
    if (!d)
        return false;
    uint8_t st[18];
    __try {
        memcpy(st, d, sizeof(st));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (*reinterpret_cast<uint32_t*>(st + 8) != s.itemId || !((st[14] | st[15] << 8) & 0x10))
        return false;
    rarity = st[16];
    level = st[17];
    return level != 0;
}

void CacheNames(void* client)
{
    g_nameSlots.clear();
    g_nameStore = nullptr;
    if (!client)
        return;
    __try {
        auto* store = *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(client) + 0xf0);
        if (!store)
            return;
        uint64_t capacity = *reinterpret_cast<uint64_t*>(store + 0x1a0);
        auto* used = *reinterpret_cast<uint64_t**>(store + 0x198);
        auto* keys = *reinterpret_cast<uint64_t**>(store + 0x1b8);
        if (capacity > 0x10000 || !used || !keys)
            return;
        for (uint64_t i = 0; i < capacity; ++i)
            if (used[i >> 6] >> (i & 63) & 1)
                g_nameSlots.emplace(keys[i], i);
        g_nameStore = store;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_nameSlots.clear();
        g_nameStore = nullptr;
    }
}

bool CustomName(void* client, uint32_t entity, char* out, size_t size)
{
    if (!g_registry || !client)
        return false;
    __try {
        auto* store = *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(client) + 0xf0);
        if (!store)
            return false;
        uint16_t types[kComponentBits];
        int n = 0;
        if (g_typeCustomName) {
            types[0] = g_typeCustomName;
            n = 1;
        } else {
            n = EntityTypes(g_registry, entity, types, kComponentBits);
        }
        for (int i = 0; i < n; ++i) {
            auto* data = static_cast<uint64_t*>(Component(g_registry, types[i], entity));
            if (!data)
                continue;
            uint32_t len = 0;
            const uint8_t* text = FindCustomString(store, *data, &len);
            if (!text || !len || len >= size)
                continue;
            memcpy(out, text, len);
            out[len] = 0;
            if (!g_typeCustomName) {
                g_typeCustomName = types[i];
                Log("chest names: CustomPlayerString is type %u", types[i]);
            }
            return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return false;
}

int DropPlants(void* client, uint32_t* ids, int n)
{
    if (!g_registry)
        return n;
    char name[64];
    for (int i = 0; i < n && !g_typeCustomName; ++i)
        CustomName(client, ids[i], name, sizeof(name));
    // A name type that none of the containers has is stale (detected in another world): look again.
    if (g_typeCustomName) {
        bool any = false;
        for (int i = 0; i < n && !any; ++i) {
            uint16_t types[kComponentBits];
            int k = EntityTypes(g_registry, ids[i], types, kComponentBits);
            any = std::find(types, types + (k > 0 ? k : 0), g_typeCustomName) != types + (k > 0 ? k : 0);
        }
        if (!any) {
            Log("chest names: type %u is on none of the %d containers - looking again", g_typeCustomName, n);
            g_typeCustomName = 0;
            for (int i = 0; i < n && !g_typeCustomName; ++i)
                CustomName(client, ids[i], name, sizeof(name));
        }
    }
    int kept = 0, dropped = 0;
    for (int i = 0; i < n; ++i) {
        uint16_t types[kComponentBits];
        int k = EntityTypes(g_registry, ids[i], types, kComponentBits);
        bool plant;
        if (g_typeCustomName) {
            plant = k > 0 && std::find(types, types + k, g_typeCustomName) == types + k;
        } else {
            Owner o;
            plant = ReadOwner(ids[i], o) && o.pageCount == 1;
        }
        if (plant)
            ++dropped;
        else
            ids[kept++] = ids[i];
    }
    // Every container a plant means the test is wrong for this base, not that it has no chests.
    if (n && !kept) {
        Log("containers: all %d looked like plants - keeping them all", n);
        return n;
    }
    static int lastDropped = -1;
    if (dropped != lastDropped)
        Log("containers: %d are plants (%s), skipped", dropped,
            g_typeCustomName ? "they can't be named" : "a single page; no chest named yet");
    lastDropped = dropped;
    return kept;
}

void* KnowledgeResource() { return g_knowledge.load(std::memory_order_relaxed); }
void* RecipeRegistryResource() { return g_recipeRegistry.load(std::memory_order_relaxed); }

const uint8_t* ItemInfo(uint32_t itemId)
{
    return LookupItem(itemId);
}

ItemDesc Describe(uint32_t itemId)
{
    ItemDesc d = {};
    wsprintfA(d.name, "item %u", itemId);
    uint8_t* info = LookupItem(itemId);
    if (!info)
        return d;
    __try {
        d.known = true;
        d.category = info[kItemCategory];
        d.ammoType = info[kItemAmmoType];
        d.maxStack = *reinterpret_cast<uint16_t*>(info + kItemMaxStack);
        if (d.category == kCategoryWeapons)
            memcpy(d.weaponType, info + kItemWeaponType, sizeof(d.weaponType));
        // BlobString: int32 offset (relative to the field) + uint32 length
        int32_t rel = *reinterpret_cast<int32_t*>(info + kItemDebugName);
        uint32_t len = *reinterpret_cast<uint32_t*>(info + kItemDebugName + 4);
        const char* s = reinterpret_cast<const char*>(info + kItemDebugName + rel);
        if (rel && len && len < sizeof(d.name)) {
            bool printable = true;
            for (uint32_t i = 0; i < len; ++i)
                printable &= s[i] >= 32 && s[i] < 127;
            if (printable && len < sizeof(d.raw)) {
                memcpy(d.raw, s, len);
                d.raw[len] = 0;
                PrettyName(d.raw, d.name, sizeof(d.name));
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return d;
}

const char* CategoryName(uint8_t category)
{
    static const char* const names[] = {"Customization", "Equipment", "Weapons", "Tools", "Instrument", "FishingRod",
                                        "BuildTools", "Consumables", "Ammunition", "Materials", "Blueprints", "Currency",
                                        "Collectibles", "AnimalFood", "PetFood", "WeaponGem", "ColorPalette"};
    return category < sizeof(names) / sizeof(names[0]) ? names[category] : "?";
}

void* InspectRegistry(uint32_t playerId)
{
    if (g_registry)
        return g_registry;
    void* best = nullptr;
    uint64_t bestCapacity = 0;
    for (auto& slot : g_seen) {
        void* reg = slot.load();
        uint16_t tmp[1];
        if (!reg || EntityTypes(reg, playerId, tmp, 1) < 0)
            continue;
        uint64_t capacity = 0;
        __try {
            capacity = *reinterpret_cast<uint64_t*>(static_cast<uint8_t*>(reg) + 0x148 + 0x10);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            continue;
        }
        if (capacity > bestCapacity) {
            best = reg;
            bestCapacity = capacity;
        }
    }
    return best;
}

int Registries(void** out, int max)
{
    int n = 0;
    for (auto& slot : g_seen)
        if (void* reg = slot.load(); reg && n < max)
            out[n++] = reg;
    return n;
}

int Types(void* registry, uint32_t entity, uint16_t* out, int max)
{
    return registry ? EntityTypes(registry, entity, out, max) : -1;
}

uint8_t* Record(void* registry, uint32_t entity)
{
    if (!registry)
        return nullptr;
    uint8_t desc[0x40] = {};
    *reinterpret_cast<void**>(desc + 0x30) = registry;
    void* iter[2] = {desc, nullptr};
    __try {
        return getEntity(iter, entity);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void* Data(void* registry, uint16_t type, uint32_t entity)
{
    return registry ? Component(registry, type, entity) : nullptr;
}

int EntitiesNear(void* registry, const float center[3], float radius, uint32_t* out, float* dist, int max)
{
    if (!registry || max <= 0)
        return 0;
    // Same entity table walk as FindContainers.
    auto* reg = static_cast<uint8_t*>(registry);
    uint8_t* map = reg + 0x148;
    int n = 0;
    __try {
        uint64_t capacity = *reinterpret_cast<uint64_t*>(map + 0x10);
        auto* used = *reinterpret_cast<uint64_t**>(map + 0x08);
        auto* ids = *reinterpret_cast<uint32_t**>(map + 0x28);
        auto* records = *reinterpret_cast<uint8_t***>(reg + 0x188);
        if (capacity > (1u << 22))
            return 0;
        for (uint64_t i = 0; i < capacity; ++i) {
            if (!(used[i >> 6] >> (i & 63) & 1))
                continue;
            uint8_t* rec = records[i];
            uint32_t id = ids[i];
            if (!rec || id < kFirstNonPlayerId)
                continue;
            auto* bits = *reinterpret_cast<uint64_t**>(rec + 0x18);
            if (!(bits[g_typePosition >> 6] >> (g_typePosition & 63) & 1))
                continue;
            auto* pos = static_cast<int64_t*>(Component(registry, g_typePosition, id));
            if (!pos)
                continue;
            float dx = pos[0] / 4294967296.0f - center[0], dy = pos[1] / 4294967296.0f - center[1],
                  dz = pos[2] / 4294967296.0f - center[2];
            float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (d > radius)
                continue;
            // keep the nearest max, sorted: append (or replace the farthest), then bubble down
            int at;
            if (n < max)
                at = n++;
            else if (d < dist[max - 1])
                at = max - 1;
            else
                continue;
            out[at] = id;
            dist[at] = d;
            for (; at > 0 && dist[at - 1] > dist[at]; --at) {
                std::swap(out[at], out[at - 1]);
                std::swap(dist[at], dist[at - 1]);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log("inspect: entity table walk failed");
    }
    return n;
}

#ifdef FIND_DEV
// Every (entity, component type, offset) whose data holds value in its first 0x200 bytes.
int ScanValue(void* registry, uint32_t value, Hit* out, int max)
{
    if (!registry || max <= 0)
        return 0;
    auto* reg = static_cast<uint8_t*>(registry);
    uint8_t* map = reg + 0x148;
    int n = 0;
    uint64_t capacity = 0;
    uint64_t* used = nullptr;
    uint32_t* ids = nullptr;
    __try {
        capacity = *reinterpret_cast<uint64_t*>(map + 0x10);
        used = *reinterpret_cast<uint64_t**>(map + 0x08);
        ids = *reinterpret_cast<uint32_t**>(map + 0x28);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    if (capacity > (1u << 22))
        return 0;
    for (uint64_t i = 0; i < capacity && n < max; ++i) {
        uint32_t id = 0;
        __try {
            if (!(used[i >> 6] >> (i & 63) & 1))
                continue;
            id = ids[i];
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            continue;
        }
        uint16_t types[640];
        int t = EntityTypes(registry, id, types, 640);
        for (int k = 0; k < t && n < max; ++k) {
            auto* data = static_cast<uint8_t*>(Component(registry, types[k], id));
            if (!data)
                continue;
            for (int off = 0; off < 0x200 && n < max; off += 4) {
                uint32_t v = 0;
                __try {
                    v = *reinterpret_cast<uint32_t*>(data + off);
                } __except (EXCEPTION_EXECUTE_HANDLER) {
                    break;
                }
                if (v == value)
                    out[n++] = {id, types[k], static_cast<uint16_t>(off)};
            }
        }
    }
    return n;
}
#endif

} // namespace inv

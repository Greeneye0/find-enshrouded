#include "recipes.h"
// Recipe registry reader.
//
// The game keeps its resources in one large allocation, written as stored: arrays and strings are
// {int32 offset from the field, uint32 count}. keen::RecipeRegistryResource starts with its
// recipes array; each RecipeInfo (0xa8 bytes, build 1273043) holds
//   + 0x10 recipe id (the player's knowledge holds it once the recipe is unlocked),
//   + 0x24 workshop id (0: your own crafting menu; an NPC's trade or a station otherwise),
//   + 0x28 inputs  {offset, count}, ItemStack 0x30 bytes each,
//   + 0x30 outputs {offset, count}, ItemStack: item GUID, then + 0x10 the item id, + 0x14 amount,
//   + 0x78 debug name {offset, length}.
// Nothing points at the registry from outside the allocation (the resource system addresses it by
// offset), so it is found by its shape: an array header whose records all look like that.
#include <windows.h>
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include "log.h"
#include "reflect.h"

namespace recipes {
namespace {

size_t kRecipeSize = 0xa8;
size_t kRecipeId = 0x10;
size_t kWorkshop = 0x24;
size_t kInputs = 0x28;
size_t kOutputs = 0x30;
size_t kDebugName = 0x78;
size_t kStackSize = 0x30;
size_t kStackItem = 0x10;
size_t kOutputSize = 0x30; // outputs were read at the inputs' stride

// Field offsets from the game's own type reflection (reflect.h); the literals are the build of 2026-11-04.
void ReadLayoutInner()
{
    kRecipeSize = reflect::Size("keen::RecipeInfo", 0xa8);
    kRecipeId = reflect::Offset("keen::RecipeInfo", "recipeId", 0x10);
    kWorkshop = reflect::Offset("keen::RecipeInfo", "workshopId", 0x24);
    kInputs = reflect::Offset("keen::RecipeInfo", "input", 0x28);
    kOutputs = reflect::Offset("keen::RecipeInfo", "output", 0x30);
    kDebugName = reflect::Offset("keen::RecipeInfo", "debugName", 0x78);
    kStackSize = reflect::Size("keen::RecipeInputResource", 0x30);
    kStackItem = reflect::Offset("keen::RecipeItemStackResource", "item", 0x10);
    kOutputSize = reflect::Size("keen::RecipeItemStackResource", 0x18);
}

std::unordered_map<uint32_t, std::vector<uint32_t>> g_madeBy; // item -> workshops
std::unordered_map<uint32_t, std::vector<uint32_t>> g_makes;  // workshop -> items
std::unordered_map<uint64_t, std::vector<uint32_t>> g_recipeIds; // workshop << 32 | item -> recipes
std::unordered_set<uint32_t> g_allRecipeIds;
std::vector<uint32_t> g_allOutputs;
std::unordered_map<uint32_t, std::vector<const uint8_t*>> g_byOutput; // item -> its recipes (records) // every recipe's output items, also your own crafting menu's
bool g_loaded = false;

struct Span {
    const uint8_t* lo;
    const uint8_t* hi;
    bool Has(const uint8_t* p, size_t n) const { return p >= lo && p <= hi && static_cast<size_t>(hi - p) >= n; }
};

// {offset, count} at field, resolved; null if it leaves the allocation.
const uint8_t* Array(const Span& s, const uint8_t* field, size_t elementSize, uint32_t& count)
{
    int32_t rel = *reinterpret_cast<const int32_t*>(field);
    count = *reinterpret_cast<const uint32_t*>(field + 4);
    if (!count)
        return field;
    const uint8_t* at = field + rel;
    return s.Has(at, static_cast<size_t>(count) * elementSize) ? at : nullptr;
}

bool LooksLikeRecipe(const Span& s, const uint8_t* r)
{
    uint32_t inputs, outputs, nameLen;
    if (!Array(s, r + kInputs, kStackSize, inputs) || inputs > 32)
        return false;
    const uint8_t* out = Array(s, r + kOutputs, kOutputSize, outputs); // none: a flame altar upgrade
    if (!out || outputs > 8)
        return false;
    const uint8_t* name = Array(s, r + kDebugName, 1, nameLen);
    if (!name || nameLen == 0 || nameLen > 255)
        return false;
    for (uint32_t i = 0; i < nameLen; ++i)
        if (name[i] < 0x20 || name[i] > 0x7e)
            return false;
    return outputs == 0 || *reinterpret_cast<const uint32_t*>(out + kStackItem) != 0;
}

// A recipes array at header: every record is a recipe. Adds them; returns how many.
int TakeRegistry(const Span& s, const uint8_t* header)
{
    uint32_t count;
    const uint8_t* records = Array(s, header, kRecipeSize, count);
    if (!records || count < 64 || count > 200000 || records <= header)
        return 0;
    // Quick checks first (most candidates fail the first record), then all of them.
    if (!LooksLikeRecipe(s, records) || !LooksLikeRecipe(s, records + (count - 1) * kRecipeSize))
        return 0;
    for (uint32_t i = 0; i < count; ++i)
        if (!LooksLikeRecipe(s, records + i * kRecipeSize))
            return 0;
    int taken = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t* r = records + i * kRecipeSize;
        uint32_t workshop = *reinterpret_cast<const uint32_t*>(r + kWorkshop);
        g_allRecipeIds.insert(*reinterpret_cast<const uint32_t*>(r + kRecipeId));
        {
            uint32_t n;
            const uint8_t* out = Array(s, r + kOutputs, kOutputSize, n);
            for (uint32_t o = 0; out && o < n; ++o) {
                g_allOutputs.push_back(*reinterpret_cast<const uint32_t*>(out + o * kOutputSize + kStackItem));
                g_byOutput[*reinterpret_cast<const uint32_t*>(out + o * kOutputSize + kStackItem)].push_back(r);
            }
        }
        if (!workshop)
            continue;
        uint32_t recipeId = *reinterpret_cast<const uint32_t*>(r + kRecipeId);
        uint32_t outputs;
        const uint8_t* out = Array(s, r + kOutputs, kOutputSize, outputs);
        for (uint32_t o = 0; o < outputs; ++o) {
            uint32_t item = *reinterpret_cast<const uint32_t*>(out + o * kOutputSize + kStackItem);
            auto& by = g_madeBy[item];
            if (std::find(by.begin(), by.end(), workshop) == by.end())
                by.push_back(workshop);
            auto& makes = g_makes[workshop];
            if (std::find(makes.begin(), makes.end(), item) == makes.end())
                makes.push_back(item);
            g_recipeIds[static_cast<uint64_t>(workshop) << 32 | item].push_back(recipeId);
        }
        ++taken;
    }
    return taken;
}

double NowMs()
{
    static LARGE_INTEGER f;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return 1000.0 * static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
}

// The region from `from` on, until the time is up: `from` becomes where it stopped (s.hi: the region is done).
int ScanRegion(const Span& s, const uint8_t*& from, double deadline)
{
    int found = 0;
    __try {
        unsigned n = 0;
        for (const uint8_t* p = from; p + 8 <= s.hi; p += 4) {
            if ((++n & 0x3ffff) == 0 && NowMs() >= deadline) { // every MB
                from = p;
                return found;
            }
            // header: positive offset to an 8-aligned array of at least 64 records
            int32_t rel = *reinterpret_cast<const int32_t*>(p);
            if (rel <= 0 || (rel & 7) || (reinterpret_cast<uintptr_t>(p + rel) & 7))
                continue;
            uint32_t count = *reinterpret_cast<const uint32_t*>(p + 4);
            if (count < 64 || count > 200000)
                continue;
            if (int n = TakeRegistry(s, p)) {
                Log("recipes: registry at %p, %u recipes, %d made at an NPC or station", p, count, n);
                found += n;
                p += 4;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log("recipes: scan stopped by an unreadable page");
    }
    from = s.hi;
    return found;
}

struct Loading {
    bool active = false;
    const uint8_t* base = nullptr;
    const uint8_t* at = nullptr;
    // The region `at` is in, asked for once (VirtualQuery takes about 2 ms to size a region of some hundred MB).
    const uint8_t* regionLo = nullptr;
    const uint8_t* regionEnd = nullptr;
    bool regionReadable = false;
    size_t total = 0;
    int found = 0, steps = 0;
    double workMs = 0;
    ULONGLONG started = 0;
};
Loading g_loading;

} // namespace

void ReadLayout() { ReadLayoutInner(); }

bool LoadStep(const void* anyGameData, double budgetMs)
{
    if (g_loaded)
        return true;
    Loading& l = g_loading;
    MEMORY_BASIC_INFORMATION mbi{};
    if (!l.active) {
        if (!anyGameData || !VirtualQuery(anyGameData, &mbi, sizeof(mbi)) || !mbi.AllocationBase)
            return true; // nothing to search: done, not loaded
        l = Loading{};
        l.active = true;
        l.base = l.at = static_cast<const uint8_t*>(mbi.AllocationBase);
        l.started = GetTickCount64();
        // a search given up half way (the game data went away) may have left some
        g_madeBy.clear(); g_makes.clear(); g_recipeIds.clear(); g_allOutputs.clear(); g_byOutput.clear(); g_allRecipeIds.clear();
    }
    const double begin = NowMs(), deadline = begin + budgetMs;
    bool done = false;
    // Each committed, readable region of the allocation (the game data is one allocation).
    for (;;) {
        if (l.at >= l.regionEnd) { // a new region
            if (!VirtualQuery(l.at, &mbi, sizeof(mbi)) || mbi.AllocationBase != l.base) {
                done = true;
                break;
            }
            l.regionLo = static_cast<const uint8_t*>(mbi.BaseAddress);
            l.regionEnd = l.regionLo + mbi.RegionSize;
            l.regionReadable = mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
                               (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE));
            if (l.at < l.regionLo)
                l.at = l.regionLo;
            if (l.regionReadable)
                l.total += mbi.RegionSize;
        }
        if (l.regionReadable) { // (freed since it was asked: the read faults and the rest of the region is skipped)
            Span s{l.regionLo, l.regionEnd};
            const uint8_t* from = l.at;
            l.found += ScanRegion(s, from, deadline);
            if (from < l.regionEnd) { // the time is up
                l.at = from;
                break;
            }
        }
        l.at = l.regionEnd;
        if (NowMs() >= deadline)
            break;
    }
    l.workMs += NowMs() - begin;
    ++l.steps;
    if (!done)
        return false;
    Log("recipes: %d recipes for %zu items at %zu workshops (%zu MB of game data, %.0f ms of work in %d slices over %llu ms)", l.found,
        g_madeBy.size(), g_makes.size(), l.total >> 20, l.workMs, l.steps, GetTickCount64() - l.started);
    g_loaded = l.found > 0;
    l = Loading{};
    return true;
}

bool Load(const void* anyGameData)
{
    while (!LoadStep(anyGameData, 1e9)) {}
    return g_loaded;
}

int TakeFromRegistry(const uint8_t* registry)
{
    __try {
        auto* resource = *reinterpret_cast<const uint8_t* const*>(registry + 0x20);
        if (!resource)
            return 0;
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(resource, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
            return 0;
        Span s{static_cast<const uint8_t*>(mbi.BaseAddress), static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize};
        if (!s.Has(resource, 16))
            return 0;
        return TakeRegistry(s, resource + 8); // RecipeRegistryResource: inputCategories, then the recipes array
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool LoadFromRegistry(const void* recipeRegistry)
{
    if (g_loaded)
        return true;
    if (!recipeRegistry || g_loading.active)
        return false;
    ULONGLONG start = GetTickCount64();
    g_madeBy.clear(); g_makes.clear(); g_recipeIds.clear(); g_allOutputs.clear(); g_byOutput.clear(); g_allRecipeIds.clear();
    int found = TakeFromRegistry(static_cast<const uint8_t*>(recipeRegistry));
    if (found <= 0)
        return false;
    Log("recipes: %d recipes for %zu items at %zu workshops (from the game's own recipe registry, %llu ms, no memory search)", found,
        g_madeBy.size(), g_makes.size(), GetTickCount64() - start);
    g_loaded = true;
    return true;
}

bool Loaded() { return g_loaded; }

const std::vector<uint32_t>* MadeBy(uint32_t itemId)
{
    auto it = g_madeBy.find(itemId);
    return it == g_madeBy.end() ? nullptr : &it->second;
}

const std::vector<uint32_t>* Makes(uint32_t workshop)
{
    auto it = g_makes.find(workshop);
    return it == g_makes.end() ? nullptr : &it->second;
}

bool IsWorkshop(uint32_t workshop) { return g_makes.count(workshop) != 0; }

const std::vector<uint32_t>& AllOutputs() { return g_allOutputs; }

bool IsRecipe(uint32_t id) { return g_allRecipeIds.count(id) != 0; }

const std::vector<uint32_t>* RecipeIds(uint32_t workshop, uint32_t itemId)
{
    auto it = g_recipeIds.find(static_cast<uint64_t>(workshop) << 32 | itemId);
    return it == g_recipeIds.end() ? nullptr : &it->second;
}

void DevDescribe(uint32_t itemId, bool (*known)(uint32_t))
{
    auto it = g_byOutput.find(itemId);
    if (it == g_byOutput.end()) {
        Log("dev recipes of %u: none", itemId);
        return;
    }
    for (const uint8_t* r : it->second) {
        __try {
            uint32_t id = *reinterpret_cast<const uint32_t*>(r + kRecipeId);
            uint32_t workshop = *reinterpret_cast<const uint32_t*>(r + kWorkshop);
            const uint8_t* q = r + 0x50; // knowledgeRequirement: id, compareValue, op, type, explicit
            const uint8_t* c = r + 0x5c; // completionRequirementQuery
            uint32_t nameLen = *reinterpret_cast<const uint32_t*>(r + kDebugName + 4);
            const char* name = reinterpret_cast<const char*>(r + kDebugName + *reinterpret_cast<const int32_t*>(r + kDebugName));
            Log("dev recipe %.*s: id %08x known %d, workshop %08x, unlock {id %08x known %d, value %u, op %u, type %u, explicit %u}, "
                "done {id %08x known %d, value %u, op %u, type %u}",
                static_cast<int>(nameLen > 80 ? 80 : nameLen), name, id, known(id), workshop,
                *reinterpret_cast<const uint32_t*>(q), known(*reinterpret_cast<const uint32_t*>(q)), *reinterpret_cast<const uint32_t*>(q + 4), q[8], q[9], q[10],
                *reinterpret_cast<const uint32_t*>(c), known(*reinterpret_cast<const uint32_t*>(c)), *reinterpret_cast<const uint32_t*>(c + 4), c[8], c[9]);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
}

} // namespace recipes

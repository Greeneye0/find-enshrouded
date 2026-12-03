#include "knowledge.h"
// Player knowledge reader.
//
// The client keeps the knowledge ids the server sent it (KnowledgeServerMessage knowledgeIds) as
// u32 arrays in the game's fixed-address pool at 0x10000000000 (build 1273043): a run of nonzero
// ids between zeros, about 1,600 for a mid-game player, a few copies of it. No pointer leads to
// them from outside the pool's own block headers, so they are found by content: long runs whose
// first entries include recipe ids. Knowledge only grows, so the union of the copies is current.
#include <windows.h>
#include <unordered_set>
#include <vector>
#include "log.h"

namespace knowledge {
namespace {

constexpr uintptr_t kPool = 0x10000000000;
constexpr size_t kMinRun = 256;       // ids in a knowledge array, at least
constexpr size_t kMaxRun = 200000;
constexpr size_t kHead = 128;         // checked for recipe ids...
constexpr int kMinRecipesInHead = 8;  // ...of which a knowledge array has about 30
constexpr ULONGLONG kRescanMs = 60000; // full scans when none is found, at most this often
// The arrays found stay readable after the game moves the list (it grows as you learn), but stop changing: a recipe
// learned since is missing from them. Before one is called not unlocked, a full scan at most this often.
constexpr ULONGLONG kFreshMs = 30000; // (a full scan takes 0.1-0.2 s: not on every search)

void* g_source = nullptr; // the game's G38Knowledge
bool g_fromGame = false;
uint32_t g_gameEntries = 0;

// The local player's knowledge map in the game's G38Knowledge: 1 read with *known set, 0 the table isn't usable
// (not received yet, or not what was expected). Layout: re/atlas/knowledge-and-recipes.md (build 2026-11-04).
int GameKnown(uint32_t id, bool* known, uint32_t* entries = nullptr)
{
    if (!g_source)
        return 0;
    __try {
        auto* g = static_cast<const uint8_t*>(g_source);
        auto* registry = *reinterpret_cast<const uint8_t* const*>(g + 0x08);
        if (!registry || registry[0xd2] != 1) // the client's registry has the one slot, the local player's
            return 0;
        auto* slot = *reinterpret_cast<const uint8_t* const*>(registry + 0x98);
        if (!slot || !slot[0x8a]) // the server hasn't sent it yet
            return 0;
        auto* bits = *reinterpret_cast<const uint64_t* const*>(slot + 0x08);
        const uint64_t slots = *reinterpret_cast<const uint64_t*>(slot + 0x10);
        auto* keys = *reinterpret_cast<const uint32_t* const*>(slot + 0x28);
        auto* values = *reinterpret_cast<const uint64_t* const*>(slot + 0x40);
        const uint32_t count = *reinterpret_cast<const uint32_t*>(slot + 0x54);
        if (!bits || !keys || !values || slots < 16 || slots > (1u << 22) || (slots & (slots - 1)) || count > slots)
            return 0;
        if (entries)
            *entries = count;
        *known = false;
        const uint64_t mask = slots - 1;
        uint64_t i = id & mask;
        for (uint64_t n = 0; n < slots; ++n, i = (i + 1) & mask) {
            if (!(bits[i >> 6] >> (i & 63) & 1))
                return 1; // an empty slot ends the probe: not in the table
            if (keys[i] == id) {
                *known = (values[i] & 1) != 0;
                return 1;
            }
        }
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

std::vector<uintptr_t> g_runs; // where the arrays were found
std::unordered_set<uint32_t> g_known;
bool g_ready = false;
ULONGLONG g_lastScan = 0;

// The run of nonzero ids at p, if it looks like knowledge: its length, else 0.
size_t RunAt(const uint32_t* p, const uint32_t* end, bool (*isRecipe)(uint32_t))
{
    size_t n = 0;
    while (p + n < end && p[n] && n < kMaxRun)
        ++n;
    if (n < kMinRun || n >= kMaxRun)
        return 0;
    int recipes = 0;
    for (size_t i = 0; i < kHead; ++i)
        recipes += isRecipe(p[i]) ? 1 : 0;
    return recipes >= kMinRecipesInHead ? n : 0;
}

// One committed region: appends the start of every knowledge run.
void ScanRegion(const uint32_t* lo, const uint32_t* hi, bool (*isRecipe)(uint32_t), std::vector<uintptr_t>& out)
{
    __try {
        const uint32_t* p = lo;
        while (p < hi) {
            if (!*p) {
                ++p;
                continue;
            }
            const uint32_t* s = p;
            while (p < hi && *p)
                ++p;
            if (static_cast<size_t>(p - s) >= kMinRun && (s == lo || !s[-1]) && RunAt(s, p, isRecipe))
                out.push_back(reinterpret_cast<uintptr_t>(s));
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

// A scan in slices: where it is, what it found, and what it cost.
struct Scan {
    bool active = false;
    uintptr_t at = 0;
    // The region `at` is in, asked for once: VirtualQuery walks the whole region to size it, about 2 ms for the
    // pool's large ones, which tripled the cost of 2 ms slices (2026-11-25).
    uintptr_t regionLo = 0, regionEnd = 0;
    bool regionReadable = false;
    std::vector<uintptr_t> found;
    ULONGLONG started = 0;
    double workMs = 0;
    int steps = 0;
};
Scan g_scan;
bool g_wanted = false;

double NowMs()
{
    static LARGE_INTEGER f;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return 1000.0 * static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
}

// As ScanRegion, from p, until the time is up: returns where it stopped (hi: the region is done). It only stops
// between runs, at a zero, so a run is never cut in two.
const uint32_t* ScanSome(const uint32_t* lo, const uint32_t* p, const uint32_t* hi, bool (*isRecipe)(uint32_t),
                         std::vector<uintptr_t>& out, double deadline)
{
    __try {
        size_t seen = 0, checkedAt = 0;
        while (p < hi) {
            if (!*p) {
                ++p;
                ++seen;
                if (seen - checkedAt >= 0x40000) { // every MB or so
                    checkedAt = seen;
                    if (NowMs() >= deadline)
                        return p;
                }
                continue;
            }
            const uint32_t* s = p;
            while (p < hi && *p)
                ++p;
            seen += static_cast<size_t>(p - s);
            if (static_cast<size_t>(p - s) >= kMinRun && (s == lo || !s[-1]) && RunAt(s, p, isRecipe))
                out.push_back(reinterpret_cast<uintptr_t>(s));
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return hi;
}

// Adds the run at start if it is still knowledge; false if it no longer is.
bool Take(uintptr_t start, bool (*isRecipe)(uint32_t))
{
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(reinterpret_cast<void*>(start), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
        !(mbi.Protect & (PAGE_READONLY | PAGE_READWRITE)) || (mbi.Protect & PAGE_GUARD))
        return false;
    auto* p = reinterpret_cast<const uint32_t*>(start);
    auto* end = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize);
    __try {
        size_t n = RunAt(p, end, isRecipe);
        if (!n)
            return false;
        for (size_t i = 0; i < n; ++i)
            g_known.insert(p[i]);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

void SetSource(void* g38Knowledge) { g_source = g38Knowledge; }
bool FromGame() { return g_fromGame; }

bool Refresh(bool (*isRecipe)(uint32_t))
{
    bool any = false;
    uint32_t entries = 0;
    const bool fromGame = GameKnown(0, &any, &entries) == 1;
    if (fromGame != g_fromGame || (fromGame && !g_gameEntries))
        Log(fromGame ? "knowledge: read from the game's own table (%u entries), no memory search" : "knowledge: the game's own table isn't there (yet): searching memory instead", entries);
    g_fromGame = fromGame;
    g_gameEntries = entries;
    if (fromGame) {
        g_wanted = false;
        g_ready = true;
        return true;
    }
    g_known.clear();
    std::vector<uintptr_t> kept;
    for (uintptr_t r : g_runs)
        if (Take(r, isRecipe))
            kept.push_back(r);
    if (kept.empty() && (!g_lastScan || GetTickCount64() - g_lastScan >= kRescanMs))
        g_wanted = true;
    g_runs = kept;
    g_ready = !g_runs.empty();
    return g_ready;
}

bool ScanPending() { return g_wanted || g_scan.active; }

bool ScanStep(bool (*isRecipe)(uint32_t), double budgetMs)
{
    if (!g_scan.active) {
        if (!g_wanted)
            return false;
        g_wanted = false;
        g_scan = Scan{};
        g_scan.active = true;
        g_scan.at = kPool;
        g_scan.started = GetTickCount64();
    }
    const double begin = NowMs(), deadline = begin + budgetMs;
    auto* base = reinterpret_cast<const uint8_t*>(kPool);
    bool done = false;
    for (;;) {
        if (g_scan.at >= g_scan.regionEnd) { // a new region
            MEMORY_BASIC_INFORMATION mbi{};
            if (!VirtualQuery(reinterpret_cast<void*>(g_scan.at), &mbi, sizeof(mbi)) || mbi.AllocationBase != base) {
                done = true;
                break;
            }
            g_scan.regionLo = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
            g_scan.regionEnd = g_scan.regionLo + mbi.RegionSize;
            g_scan.regionReadable = mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
                                    (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE));
            if (g_scan.at < g_scan.regionLo)
                g_scan.at = g_scan.regionLo;
        }
        if (g_scan.regionReadable) { // (freed since it was asked: the read faults and the rest of the region is skipped)
            auto* lo = reinterpret_cast<const uint32_t*>(g_scan.regionLo);
            auto* hi = lo + (g_scan.regionEnd - g_scan.regionLo) / 4;
            const uint32_t* stopped = ScanSome(lo, reinterpret_cast<const uint32_t*>(g_scan.at), hi, isRecipe, g_scan.found, deadline);
            if (stopped < hi) { // the time is up
                g_scan.at = reinterpret_cast<uintptr_t>(stopped);
                break;
            }
        }
        g_scan.at = g_scan.regionEnd;
        if (NowMs() >= deadline)
            break;
    }
    g_scan.workMs += NowMs() - begin;
    ++g_scan.steps;
    if (!done)
        return false;
    g_known.clear();
    std::vector<uintptr_t> kept;
    for (uintptr_t r : g_scan.found)
        if (Take(r, isRecipe))
            kept.push_back(r);
    g_runs = kept;
    g_ready = !g_runs.empty();
    g_lastScan = GetTickCount64();
    Log("knowledge: %zu arrays, %zu ids (%.0f ms of work in %d slices over %llu ms)", kept.size(), g_known.size(), g_scan.workMs,
        g_scan.steps, g_lastScan - g_scan.started);
    g_scan = Scan{};
    return true;
}

bool Ready() { return g_ready; }

bool Known(uint32_t id)
{
    bool known = false;
    if (g_fromGame && GameKnown(id, &known) == 1)
        return known;
    return g_known.count(id) != 0;
}

bool KnownOrAsk(uint32_t id)
{
    if (Known(id))
        return true;
    if (g_fromGame)
        return false; // the game's table is always current
    if (!g_lastScan || GetTickCount64() - g_lastScan >= kFreshMs)
        g_wanted = true;
    return false;
}

} // namespace knowledge

#pragma once
// The nodes of the open skill tree, all of them.
//
// The Skills page's state block has room for 256 nodes. Its Init (FUN_140d6e220, build of 2026-12-15) copies the game's
// node records into it and stops when it is full, and keeps a pointer to where the records came from. The game itself has
// 243 nodes; mods add more (Flameborn Skills: 67). Past 256 Kiln draws the page itself and leaves only a few nodes in the
// block (the hovered, the selected...), so a search over the block finds next to nothing, not even the game's own skills.
//
// The records are a map with a slot per node: a bit set of the slots in use (pointer, then how many slots), and the
// records themselves, one after another. Every node of the tree has one, whichever mod added it.
//
// A mod can also put a tree of its own on the page (Ascension's Paragon tab): then the block's entries point at records
// that are not in the map, and the block is what the player sees.
//
// Plain reads of game memory: call it under __try. Tested offline (tools/skill-nodes-tests.cpp).
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace skill_nodes {

constexpr int kMaxNodes = 4096;          // as many as Kiln shows
constexpr uint64_t kMaxSlots = 1u << 16; // more is not a node map

struct Layout {
    // the page's block
    size_t entries, entrySize, count, entryRecord;
    // block -> the records' map, and the map (0: not found in this build, the block's own list is used)
    size_t records, mapBits, mapSlots, mapValues, recordSize;
};

template <class T> T At(const uint8_t* p, size_t off)
{
    T v;
    memcpy(&v, p + off, sizeof(T));
    return v;
}

// The page's own list: 256 nodes at most.
inline int FromPage(const uint8_t* block, const Layout& l, const uint8_t** out, int max)
{
    int n = At<uint16_t>(block, l.count), k = 0;
    const int room = static_cast<int>((l.count - l.entries) / l.entrySize);
    for (int i = 0; i < n && i < room && k < max; ++i)
        if (auto* rec = At<const uint8_t*>(block, l.entries + i * l.entrySize + l.entryRecord))
            out[k++] = rec;
    return k;
}

// Every node of the tree the page was filled from; 0 when there is no such map or the page shows another tree.
inline int FromMap(const uint8_t* block, const Layout& l, const uint8_t** out, int max)
{
    if (!l.records || !l.mapBits || !l.mapSlots || !l.mapValues || l.recordSize < 0x20)
        return 0;
    auto* map = At<const uint8_t*>(block, l.records);
    if (!map || (reinterpret_cast<uintptr_t>(map) & 7))
        return 0;
    auto* bits = At<const uint8_t*>(map, l.mapBits);
    auto* values = At<const uint8_t*>(map, l.mapValues);
    const uint64_t slots = At<uint64_t>(map, l.mapSlots);
    if (!bits || !values || !slots || slots > kMaxSlots || (reinterpret_cast<uintptr_t>(values) & 3))
        return 0;
    const uint8_t* end = values + slots * l.recordSize;
    const int n = At<uint16_t>(block, l.count), room = static_cast<int>((l.count - l.entries) / l.entrySize);
    for (int i = 0; i < n && i < room; ++i) {
        auto* rec = At<const uint8_t*>(block, l.entries + i * l.entrySize + l.entryRecord);
        if (rec && (rec < values || rec >= end || (rec - values) % l.recordSize))
            return 0; // another tree is on the page
    }
    int k = 0;
    for (uint64_t s = 0; s < slots && k < max; ++s) {
        if (!(s & 63) && !At<uint64_t>(bits, (s >> 6) * 8)) {
            s |= 63; // none of these 64
            continue;
        }
        if (!(At<uint64_t>(bits, (s >> 6) * 8) >> (s & 63) & 1))
            continue;
        const uint8_t* rec = values + s * l.recordSize;
        if (At<uint32_t>(rec, 0))
            out[k++] = rec;
    }
    return k;
}

// The middle of the tree: the ring of its root nodes. A mod's section can have a root of its own, far from the ring;
// roots much farther out than most are left out. False without roots.
inline bool Middle(const float* xy, int n, float& cx, float& cy)
{
    if (n <= 0)
        return false;
    // Start from the medians: a few far roots hardly move them.
    auto median = [&](int axis) {
        for (int i = 0; i < n; ++i) {
            int below = 0, same = 0;
            for (int j = 0; j < n; ++j) {
                below += xy[j * 2 + axis] < xy[i * 2 + axis];
                same += xy[j * 2 + axis] == xy[i * 2 + axis];
            }
            if (below <= n / 2 && below + same > n / 2)
                return xy[i * 2 + axis];
        }
        return xy[axis];
    };
    const float mx = median(0), my = median(1);
    auto distance = [&](int i) { return std::hypot(xy[i * 2] - mx, xy[i * 2 + 1] - my); };
    float usual = 0; // the median distance
    for (int i = 0; i < n; ++i) {
        int below = 0;
        for (int j = 0; j < n; ++j)
            below += distance(j) <= distance(i);
        if (below > n / 2 && (usual == 0 || distance(i) < usual))
            usual = distance(i);
    }
    int k = 0;
    cx = cy = 0;
    for (int i = 0; i < n; ++i)
        if (distance(i) <= usual * 2.5f + 1.0f) {
            cx += xy[i * 2];
            cy += xy[i * 2 + 1];
            ++k;
        }
    if (!k)
        return false;
    cx /= k;
    cy /= k;
    return true;
}

} // namespace skill_nodes

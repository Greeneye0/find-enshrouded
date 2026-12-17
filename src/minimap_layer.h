#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
// Find's through-wall marks under The Worst Map Mod's minimap.
//
// The game sorts its UI by a draw key, (layer order << 8) | 0x80, higher on top. The HUD's world markers, where Find draws, are
// order 3; the map mod's minimap is a layer of its own ("minimapHudLayer") at order 2, so a lit chest behind it on screen was
// drawn over the map. While that layer is live, Find's marks go just under its key. Nothing here needs the map mod: no layer of
// that name, nothing changes.
//
// The UI context and its layer table, from the game's own begin-layer code (re/atlas/decomp/layerord2/11bf610). Any value that
// isn't as expected leaves the key alone, and the marks then draw as they always did.
namespace minimap_layer {
constexpr char kName[] = "minimapHudLayer";
constexpr uint32_t kMaxAge = 8; // UI passes since the layer was last begun (the game makes four a frame)

template <class T> T Get(const void* p, size_t at)
{
    T v;
    memcpy(&v, static_cast<const uint8_t*>(p) + at, sizeof(v));
    return v;
}
template <class T> void Put(void* p, size_t at, T v) { memcpy(static_cast<uint8_t*>(p) + at, &v, sizeof(v)); }

constexpr uint64_t Hash(const char* s, uint64_t h = 0xcbf29ce484222325ull)
{
    for (; *s; ++s) h = (h ^ static_cast<uint8_t>(*s)) * 0x100000001b3ull;
    return h;
}

// The game's id of the layer in a UI window (the window's id is at +0x44): its name, then " [n]" with the id's low four bits,
// or the name alone in a window without an id.
constexpr uint64_t LayerId(uint32_t window)
{
    const uint64_t h = Hash(kName);
    if (!window) return h;
    const uint32_t n = window & 0xf;
    const char digits[] = {n >= 10 ? '1' : static_cast<char>('0' + n), n >= 10 ? static_cast<char>('0' + n - 10) : '\0', '\0'};
    return Hash("]", Hash(digits, Hash(" [", h)));
}

// The draw key of the minimap's layer, 0 when it isn't showing.
inline uint16_t Key(const void* ctx, uint32_t window)
{
    const auto* table = Get<const uint8_t*>(ctx, 0);
    if (!table) return 0;
    const uint32_t mask = Get<uint32_t>(table, 0x150);
    const auto* buckets = Get<const uint8_t*>(table, 0x130);
    if (!mask || !buckets) return 0;
    const uint64_t name = LayerId(window);
    const auto* node = Get<const uint8_t*>(buckets, (static_cast<uint32_t>(name) & mask) * size_t{8});
    for (int i = 0; node && i < 64; ++i, node = Get<const uint8_t*>(node, 8)) {
        if (Get<uint64_t>(node, 0) != name) continue;
        const auto* layer = node + 0x18;
        const uint32_t since = Get<uint32_t>(ctx, 0x6cec) - Get<uint32_t>(layer, 0x80);
        const uint32_t order = Get<uint32_t>(layer, 0x7c);
        return since <= kMaxAge && order && order < 0x100 ? static_cast<uint16_t>(order << 8 | 0x80) : uint16_t{0};
    }
    return 0;
}

struct Saved {
    void* ctx = nullptr;
    void* list = nullptr;
    uint16_t key = 0;
};

inline void SetKey(void* ctx, void* list, uint16_t key)
{
    Put(ctx, 0x6ce8, key);
    Put(list, 0x35214, key);
    Put(list, 0x352d2, uint8_t{0}); // a new batch, as the game does when the key changes
}

// Sends what is drawn next under the minimap. False (nothing changed) when there is none, or this pass doesn't draw.
inline bool Begin(void* ctx, uint32_t window, Saved& saved)
{
    if (saved.ctx || !ctx || Get<uint32_t>(ctx, 8) != 4) return false;
    void* list = Get<void*>(ctx, 0x6ce0);
    if (!list) return false;
    const uint16_t now = Get<uint16_t>(ctx, 0x6ce8);
    if ((now & 0xff) != 0x80 || Get<uint16_t>(list, 0x35214) != now) return false;
    const uint16_t map = Key(ctx, window);
    if (!map || now < map) return false;
    saved = {ctx, list, now};
    SetKey(ctx, list, static_cast<uint16_t>(map - 1));
    return true;
}

inline void End(Saved& saved)
{
    if (!saved.ctx) return;
    const Saved s = saved;
    saved = {};
    SetKey(s.ctx, s.list, s.key);
}
} // namespace minimap_layer

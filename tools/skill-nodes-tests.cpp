// Offline tests of src/skill_nodes.h: which nodes skill search reads, with and without mods that add skills.
#include <cstdio>
#include <vector>
#include "../src/skill_nodes.h"

static int failed = 0;
static void Check(const char* what, bool ok) { printf("%-86s %s\n", what, ok ? "OK" : "FAILED"); failed += !ok; }

// The game's offsets (build of 2026-12-15).
static const skill_nodes::Layout kGame{0x80, 0x50, 0x5080, 0x48, 0x5e00, 0x08, 0x10, 0x40, 0x44};

struct Page {
    alignas(16) uint8_t block[0x5e08] = {};
    alignas(16) uint8_t map[0x80] = {};
    std::vector<uint64_t> bits;
    std::vector<uint8_t> values;
    uint64_t slots;

    // nodes records in a map of so many slots, every step-th slot in use.
    Page(int nodes, uint64_t slots_, int step = 1) : bits(slots_ / 64 + 1), values(slots_ * 0x44), slots(slots_)
    {
        for (int i = 0; i < nodes; ++i) {
            uint64_t s = uint64_t(i) * step;
            bits[s / 64] |= 1ull << (s % 64);
            uint32_t id = 1000 + i;
            memcpy(&values[s * 0x44], &id, 4);
        }
        Put(map, 0x08, bits.data());
        Put(map, 0x10, slots);
        Put(map, 0x40, values.data());
        Put(block, 0x5e00, map);
        // What the game's Init does: the first 256 of them.
        for (int i = 0; i < nodes && i < 256; ++i)
            Entry(i, &values[uint64_t(i) * step * 0x44]);
        Count(nodes < 256 ? nodes : 256);
    }
    template <class T> static void Put(uint8_t* p, size_t off, T v) { memcpy(p + off, &v, sizeof(v)); }
    void Entry(int i, const uint8_t* rec) { Put(block, 0x80 + i * 0x50 + 0x48, rec); }
    void Count(int n) { Put(block, 0x5080, uint16_t(n)); }
};

static const uint8_t* g_out[skill_nodes::kMaxNodes];
static int Map(const Page& p, const skill_nodes::Layout& l = kGame) { return skill_nodes::FromMap(p.block, l, g_out, skill_nodes::kMaxNodes); }
static int Own(const Page& p) { return skill_nodes::FromPage(p.block, kGame, g_out, skill_nodes::kMaxNodes); }
static uint32_t Id(int i) { return skill_nodes::At<uint32_t>(g_out[i], 0); }

int main()
{
    {
        Page p(243, 256);
        Check("the game's own 243 skills: all from the map", Map(p) == 243 && Id(0) == 1000 && Id(242) == 1242);
        Check("...and the page's own list has the same", Own(p) == 243 && Id(242) == 1242);
    }
    {
        Page p(310, 512);
        Check("310 skills (Flameborn Skills): all 310 from the map", Map(p) == 310 && Id(309) == 1309);
        Check("...the page's own list stops at 256", Own(p) == 256);
        // Kiln draws a tree this big itself: only a few nodes stay in the page's list.
        p.Entry(0, &p.values[300 * 0x44]);
        p.Entry(1, &p.values[7 * 0x44]);
        p.Count(2);
        Check("...with Kiln drawing it (2 nodes on the page's list): still all 310", Map(p) == 310);
        p.Count(0);
        Check("...with nothing on the page's list: still all 310", Map(p) == 310);
    }
    {
        Page p(300, 1000, 3);
        Check("gaps between the nodes and a last part word", Map(p) == 300 && Id(299) == 1299);
    }
    {
        Page p(65, 4096, 63);
        Check("long gaps (whole words without a node)", Map(p) == 65 && Id(64) == 1064);
    }
    {
        Page p(5000, 8192);
        Check("more than Find lists: stops at 4096", Map(p) == 4096);
    }
    {
        Page p(243, 256);
        std::vector<uint8_t> other(3 * 0x44, 1);
        for (int i = 0; i < 3; ++i)
            p.Entry(i, &other[i * 0x44]);
        p.Count(3);
        Check("another mod's tree on the page (Ascension's Paragon tab): not the map", Map(p) == 0);
        Check("...the page's own list is that tree", Own(p) == 3 && g_out[0] == other.data());
    }
    {
        Page p(243, 256);
        skill_nodes::Layout l = kGame;
        l.records = 0;
        Check("a game update hid the map's place: the page's own list", Map(p, l) == 0 && Own(p) == 243);
        Page::Put(p.block, 0x5e00, uint64_t(0));
        Check("no map yet (the page never filled)", Map(p) == 0);
    }
    {
        Page p(243, 256);
        Page::Put(p.map, 0x10, uint64_t(1) << 40);
        Check("not a map (an impossible size)", Map(p) == 0);
        Page::Put(p.map, 0x10, uint64_t(0));
        Check("not a map (no slots)", Map(p) == 0);
    }
    {
        Page p(243, 256);
        p.Count(60000);
        Check("a count past the page's room stays inside it", Own(p) <= 256);
    }
    {
        // Twelve roots on a ring around (3000, 3000), as the game's.
        float xy[20 * 2];
        for (int i = 0; i < 12; ++i) {
            xy[i * 2] = 3000 + 400 * std::cos(i * 0.5235988f);
            xy[i * 2 + 1] = 3000 + 400 * std::sin(i * 0.5235988f);
        }
        float x = 0, y = 0;
        auto near_ = [&](float d) { return std::hypot(x - 3000, y - 3000) < d; };
        Check("the middle of the game's twelve roots", skill_nodes::Middle(xy, 12, x, y) && near_(1));
        xy[24] = 9000, xy[25] = 3000;
        Check("a mod's root far away doesn't move it", skill_nodes::Middle(xy, 13, x, y) && near_(1));
        xy[24] = 3000, xy[25] = 3400;
        Check("a mod's root on the ring barely does", skill_nodes::Middle(xy, 13, x, y) && near_(40));
        Check("one root", skill_nodes::Middle(xy + 24, 1, x, y) && x == 3000 && y == 3400);
        Check("no roots", !skill_nodes::Middle(xy, 0, x, y));
    }
    printf(failed ? "%d FAILED\n" : "all passed\n", failed);
    return failed ? 1 : 0;
}

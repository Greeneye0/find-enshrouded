// Offline tests of src/setup_match.h: InventorySetup told from Position (Indiscriminate's log, 2026-12-24: in a base
// where Position passed for it, Find read only the first 8 slots of each chest and half of the containers).
#include <cstdio>
#include <cstring>
#include <set>
#include "../src/setup_match.h"
using namespace inv::detail;

static int failed = 0;
static void Check(const char* what, bool ok) { printf("%-86s %s\n", what, ok ? "OK" : "FAILED"); failed += !ok; }

// The scoring before the fix (1.2.26 and earlier).
template <class F> static int OldScore(const uint32_t* ids, const uint8_t* kinds, F&& has)
{
    int score = 0;
    for (int k = 0; k < 16; ++k)
        if (ids[k] >= 0x400 && kinds[k] >= 1 && kinds[k] <= 5 && has(ids[k])) ++score;
    return score;
}

struct Raw { uint32_t ids[16]; uint8_t kinds[16]; };
// Neighbouring Position components (int64 x, y, z with 32 fraction bits) as they lie in memory.
static Raw Positions(double x, double y, double z)
{
    int64_t v[12];
    for (int e = 0; e < 4; ++e) {
        v[e * 3] = static_cast<int64_t>((x + e * 1.37) * 4294967296.0);
        v[e * 3 + 1] = static_cast<int64_t>((y + 0.21) * 4294967296.0);
        v[e * 3 + 2] = static_cast<int64_t>((z + e * 0.73) * 4294967296.0);
    }
    Raw r;
    memcpy(&r, v, sizeof(r));
    return r;
}

int main()
{
    // Entity ids are given out from 0x400, so in a world with many containers most low ids have an inventory.
    auto has = [](uint32_t id) { return id >= 0x400 && id < 0x2000; };

    Raw one{}; // a chest with a single page: itself
    one.ids[0] = 4310; one.kinds[0] = 4;
    Raw three{}; // a bigger one
    three.ids[0] = 4310; three.ids[1] = 4311; three.ids[2] = 4312;
    three.kinds[0] = three.kinds[1] = three.kinds[2] = 4;
    Raw you{}; // a character: itself worn, then bags
    you.ids[0] = 1; you.kinds[0] = 2; you.ids[1] = 1300; you.kinds[1] = 4; you.ids[2] = 1301; you.kinds[2] = 1;

    Check("a one-page chest's setup scores 1", SetupScore(one.ids, one.kinds, has) == 1);
    Check("a three-page chest's setup scores 3", SetupScore(three.ids, three.kinds, has) == 3);
    Check("a character links itself as equipment", LinksOwnEquipment(you.ids, you.kinds, 1));
    Check("a chest doesn't link a character", !LinksOwnEquipment(three.ids, three.kinds, 1));

    int oldFooled = 0, newFooled = 0, newOwn = 0, bases = 0, inRange = 0, outOfRange = 0;
    for (int x = 300; x < 9000; x += 97)
        for (int z = 300; z < 9000; z += 89) {
            Raw p = Positions(x + 0.31, 843.5, z + 0.47);
            ++bases;
            const bool fooled = OldScore(p.ids, p.kinds, has) >= OldScore(one.ids, one.kinds, has); // a tie went to the lower type
            oldFooled += fooled;
            if (fooled) (((x >= 1020 && x < 1536) || (z >= 1020 && z < 1536)) ? inRange : outOfRange)++;
            newFooled += SetupScore(p.ids, p.kinds, has) > 0;
            newOwn += LinksOwnEquipment(p.ids, p.kinds, 1);
        }
    printf("   of %d base positions the old scoring took Position for a one-page chest's setup in %d (x or z in 1024-1535: %d, elsewhere: %d)\n",
           bases, oldFooled, inRange, outOfRange);
    Check("the old scoring is fooled somewhere (the bug is reproduced)", oldFooled > 0);
    Check("the new scoring is fooled nowhere", newFooled == 0);
    Check("Position never passes for a character's own setup", newOwn == 0);
    puts(failed ? "FAILED" : "ALL OK");
    return failed ? 1 : 0;
}

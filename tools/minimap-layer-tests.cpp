// Offline tests of src/minimap_layer.h on a made-up UI context. build/run: tools\minimap-layer-tests.bat
#include <cstdio>
#include <vector>
#include "../src/minimap_layer.h"
using namespace minimap_layer;
static bool ok = true;
static void Check(const char* what, bool good) { printf("%-60s %s\n", what, good ? "OK" : "FAIL"); ok &= good; }
int main()
{
    std::vector<uint8_t> ctx(0x7000), table(0x200), list(0x35400), node(0x100), other(0x100);
    std::vector<uint8_t*> buckets(16);
    Put(ctx.data(), 0, table.data());
    Put(ctx.data(), 8, uint32_t{4});
    Put(ctx.data(), 0x6ce0, list.data());
    Put(ctx.data(), 0x6cec, uint32_t{1000});
    Put(table.data(), 0x150, uint32_t{15});
    Put(table.data(), 0x130, buckets.data());
    auto reset = [&](uint16_t key) { Put(ctx.data(), 0x6ce8, key); Put(list.data(), 0x35214, key); Put(list.data(), 0x352d2, uint8_t{1}); };
    auto keys = [&](uint16_t key) { return Get<uint16_t>(ctx.data(), 0x6ce8) == key && Get<uint16_t>(list.data(), 0x35214) == key; };
    Saved s;
    Check("the layer's id, as read in the game (window 0x20)", LayerId(0x20) == 0xb35d14d4d39e73e4ull);
    Check("the layer's id in other windows", LayerId(0) == Hash("minimapHudLayer") && LayerId(0x1c) == Hash("minimapHudLayer [12]"));
    reset(0x380);
    Check("no map mod: nothing changes", !Begin(ctx.data(), 0x20, s) && keys(0x380) && list[0x352d2] == 1);
    // another layer first in the same bucket, then the minimap's
    Put(other.data(), 0, uint64_t{1});
    Put(other.data(), 8, node.data());
    Put(node.data(), 0, Hash("minimapHudLayer [0]"));
    Put(node.data(), 0x18 + 0x7c, uint32_t{2});
    Put(node.data(), 0x18 + 0x80, uint32_t{999});
    buckets[Hash("minimapHudLayer [0]") & 15] = other.data();
    Check("minimap showing: just under it, in a new batch", Begin(ctx.data(), 0x20, s) && keys(0x27f) && list[0x352d2] == 0);
    Check("a second begin keeps the first one's key", !Begin(ctx.data(), 0x20, s) && keys(0x27f));
    End(s);
    Check("put back after", keys(0x380) && !s.ctx);
    End(s);
    Check("a second end does nothing", keys(0x380));
    Put(node.data(), 0x18 + 0x80, uint32_t{900});
    Check("minimap hidden a while ago: nothing changes", !Begin(ctx.data(), 0x20, s) && keys(0x380));
    Put(node.data(), 0x18 + 0x80, uint32_t{1000});
    Put(ctx.data(), 8, uint32_t{1});
    Check("a pass that doesn't draw: nothing changes", !Begin(ctx.data(), 0x20, s) && keys(0x380));
    Put(ctx.data(), 8, uint32_t{4});
    Put(list.data(), 0x35214, uint16_t{0x123});
    Check("keys that don't agree (moved by a patch): nothing changes", !Begin(ctx.data(), 0x20, s) && Get<uint16_t>(ctx.data(), 0x6ce8) == 0x380);
    reset(0x180);
    Check("already under the minimap: nothing changes", !Begin(ctx.data(), 0x20, s) && keys(0x180));
    return ok ? 0 : 1;
}

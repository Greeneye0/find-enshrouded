#include "kiln_controls.h"
#include <windows.h>
#include "config.h"
#include "find.h"
#include "hotapi.h"
#include "inventory.h"
#include "log.h"
#include "ui.h"

#define FIND_VERSION "1.2.26"

bool LoadProxyTargets();

namespace find {
void ResolveLayout();
bool HotPrepare();
bool HotReady();
void HotResume();
}

// Hooks the game, once per process: the standalone wsock32.dll and the Greeneye Loader's copy
// may both be installed, and the first to start wins (a reload belongs to the first).
static bool StartFind(const char* how, const GreeneyeHost* host)
{
    if (!greeneye::ClaimProcess(L"Find", host))
        return false;
    LogInit();
    const bool reload = hot::host && hot::host->generation > 1;
    Log("Find " FIND_VERSION " loaded (%s%s, thread %lu, %s)", how, reload ? ", reloaded" : "", GetCurrentThreadId(),
        reload ? "while the game runs" : ui::Client() ? "in a world already" : "before the game starts");
    Config config = LoadConfig();
    find::ResolveLayout();
    if (!ui::Init() || !inv::Init() || !find::Init(config)) {
        Log("inactive: this game version is not supported");
        return false;
    }
    Log("ready: %s to find; chests glow %gs at most, %gs after you come within %gm", greeneye::input::BindingToText(config.keys.open).c_str(),
        config.glow.glowSeconds, config.glow.nearSeconds, config.glow.nearMeters);
    return true;
}

// Greeneye Loader (greeneye\find\find.dll): find.ini and find.log live in that folder; an
// existing find.ini moves there from the game folder once. With the loader's API 2 every hook
// goes through the loader, so Find can be reloaded while the game runs (generation 2, 3...).
// The Worst Map Mod runs its Find box on this dialog. It finds the other functions by their bytes; this one's bytes change
// with the compiler's inlining (Find 1.2.9 broke it that way), so it goes by name. Its presence also says the dialog's
// fields are where the map writes them.
extern "C" __declspec(dllexport) void FindMapDialogReset(ui::Dialog* dialog)
{
    ui::ClearDialog(dialog);
}

// The game's checkbox after the dialog's tips, as Find's Exact match draws it, for the map's Find box: shown or not,
// ticked or not, its label (UTF-8, copied) and the keys that switch it in find.ini's format ("Ctrl+E, Pad:Y"; the
// controller's button is shown next to the box). Call each frame before drawing the dialog.
extern "C" __declspec(dllexport) void FindMapDialogCheckbox(ui::Dialog* dialog, bool shown, bool on, const char* label,
                                                            const char* keys)
{
    if (dialog)
        ui::SetDialogCheckbox(dialog, shown, on, label ? label : "", greeneye::input::MakeBinding(keys ? keys : ""));
}

// Whether a UI point (the dialog's cursor units) is on that checkbox or its label, as last drawn: a click there switches it.
extern "C" __declspec(dllexport) bool FindMapDialogCheckboxAt(ui::Dialog* dialog, float x, float y)
{
    return dialog && ui::DialogCheckboxAt(dialog, x, y);
}

// For the map mod: what Find's search lights right now, to pin on its maps. xyz gets x, y, z (world units, the game's
// own positions, y up) per target and entities their ids; either may be null. Returns how many targets there are
// (more than max when they don't all fit); generation changes with every new search. Safe from any thread.
extern "C" __declspec(dllexport) int FindFoundTargets(float* xyz, uint32_t* entities, int max, uint32_t* generation)
{
    return find::FoundTargets(xyz, entities, max, generation);
}

GREENEYE_MOD_START
{
    if (!greeneye::HostOk(host) || host->side != kGreeneyeClient)
        return false;
    hot::host = greeneye::HostHasHooks(host) ? host : nullptr;
    greeneye::UseHost(host); // the shared code's host: ui_mesh.h finds the through-wall outlines' functions with it
    greeneye::SetDataDir(kiln_controls::Storage(host->modDir,"find"));
    kiln_controls::Import(L"find.ini");
    greeneye::Migrate("find.ini");
    return StartFind("Greeneye Loader", host);
}

// Before a newer Find replaces this one: wait while the search dialog is open, then put the
// chests' highlight back (the render hook restores it) and stop drawing; resume if it fails.
static const GreeneyeHot kHot = {sizeof(GreeneyeHot), &find::HotPrepare, &find::HotReady, &find::HotResume};
GREENEYE_MOD_HOT
{
    return &kHot;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;
    DisableThreadLibraryCalls(instance);
    // Under any other name this is the Greeneye Loader's copy, started by GreeneyeModStart.
    if (!greeneye::LoadedAs(instance, L"wsock32.dll"))
        return TRUE;
    if (!LoadProxyTargets())
        return FALSE;

    // Only act inside the game itself, not tools that happen to load wsock32.dll from here.
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (!wcsstr(_wcslwr(exe), L"\\enshrouded.exe"))
        return TRUE;

    greeneye::UseGameDirForData();
    StartFind("standalone", nullptr);
    return TRUE;
}

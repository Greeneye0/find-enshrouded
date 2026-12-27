#include "../../common/field_id.h"
#include "../../common/ui_mesh.h"
#include "hotapi.h"
#include "../../common/game_hints.h"
#include "../../common/text_wrap.h"
// The game's immediate-mode UI (build 1269579).
//
// G = *0x14281b498. *(G + 200): UI assets and localized texts (image references are 16 bytes,
// texts are 16-byte keys hashed with fnv1a32). *(**(G + 0xd0) + 0x38): the client.
//
// World markers copy 140c32210, the HUD's waypoint marker (inside "SpatialElementsWindow"):
//   140a43f80 Project(G, &out{x, y, ..}, client + ClientViewOffset() view, client + ClientViewOffset() + 0x40 projection,
//             &worldPos, &clamp{4 floats, u8 enabled at +0x10}) -> in front of the camera
//   a child widget (140a2e6c0 Begin, handle at +8) placed at the point, holding a 32x32 child
//   centred on it that draws three images: fill (assets + 0xbae8, colour assets + 0xe448),
//   outline (+0xbaf8, 0xcd000000) and the marker icon (+0xbb08, white).
//   Widget handle: +0x70 packed position (x, y floats), size via 1411b1050, rect at +0x114.
//   Image handle: 140a3d3c0(140a3c2c0(), &tmp, &ref); drawn by 140a3a6c0(widget, rect,
//   &image, &colour{u32, float}).
//
// Text input dialog: 140cc8e30(desc) draws it for one frame (0 open, 1 cancel, 2 confirm).
//   desc (initialised by 140b12d70): +0x160 1 = password (masked, eye toggle), +0x18 -> text {ptr, len, cap, ..},
//   +0x20 button pointers {data, count, capacity}, +0xa0 title text, +0xb8 the field's
//   starting text (copied in when the dialog opens), +0xd0 lines shown between the field and
//   the buttons {Text* data, count, capacity; 4 inline}, +0x158 max length (the text buffer
//   has no grow function, so never more than its capacity),
//   +0x164 width.
//   button: +0x04 0x10202 (+0x07 set when clicked), +0x08 0x100, +0x10 3, +0x4c 10.0,
//   +0x50 5.0, +0x54 1.0, +0x58 1, +0x78 label text.
//   The field (140b12120) keeps what is typed in its own edit state, looked up every frame by
//   140af9040 FieldState(field, text field id, 1) (0x1990 bytes); the state takes the
//   desc's text only when it is created. 1411b0370 SetEditText(&result, state + 0x10, &utf8)
//   replaces the edited text and puts the cursor at its end; Find calls it while its own
//   dialog draws, from the dialog's own "call FieldState"s (redirected), so FieldState's bytes
//   and its other callers stay as they are for XHL.
//   Under the buttons Find adds a small hint line: the dialog ends its button row with
//   140a31b70 EndWidget(&row) (the call followed by "mov rsi, [rsp+0xc00]; cmp [rbp+0x28], r15b");
//   that one call is redirected to draw a text label right after it, so the label is laid out
//   below the buttons. EndWidget itself stays untouched: XHL's mod loader finds it by its bytes. Labels as the main menu draws its small texts:
//   140b0c760 BeginLabel(label, text, style, 0) (label: +0x08 widget, whose +0x6c is the
//   alignment; +0x3d 1; +0xb0 colour u32 + alpha float), 140b13f50 EndLabel(label); the small
//   text style is assets + 0x10bbc.
#include <windows.h>
#include <intrin.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <vector>
#include "log.h"
#include "scan.h"
#include "ui.h"
#include "layout_table.h"
#include "projection_frame.h"
#include "minimap_layer.h"
#include "list_rows.h"

namespace ui {
namespace {

using ProjectFn = bool (*)(void* g, float* out, const void* view, const void* proj, const float* pos, const void* clamp);
using BeginWidgetFn = void (*)(void* widget, uint64_t parent);
using EndWidgetFn = void (*)(void* widget);
using SetSizeFn = void (*)(void* handle, uint64_t packedSize);
using UiCtxFn = void* (*)();
using ImageFn = uint32_t* (*)(void* ctx, void* tmp, const void* ref);
using DrawImageFn = void (*)(void* widget, const float* rect, const uint32_t* image, const uint64_t* colour);
using DialogFn = int (*)(void* desc);
using DialogInitFn = void (*)(void* desc);
using LocaTextFn = Text* (*)(Text* out, uint32_t key);
using FieldStateFn = uint8_t* (*)(void* field, uint64_t id, uint32_t create);
using SetEditTextFn = uint64_t* (*)(uint64_t* result, uint8_t* edit, const void* utf8);
using BeginLabelFn = void (*)(uint8_t* label, const Text* text, const uint8_t* style, uint8_t flag);
using EndLabelFn = void (*)(uint8_t* label);

void** g_root = nullptr;
ProjectFn g_project = nullptr;
BeginWidgetFn g_begin = nullptr;
EndWidgetFn g_end = nullptr;
SetSizeFn g_setSize = nullptr;
UiCtxFn g_uiCtx = nullptr;
ImageFn g_image = nullptr;
DrawImageFn g_drawImage = nullptr;
DialogFn g_dialog = nullptr;
DialogInitFn g_dialogInit = nullptr;
LocaTextFn g_locaText = nullptr;
FieldStateFn g_originalFieldState = nullptr;
SetEditTextFn g_setEditText = nullptr;
uint64_t g_textFieldId = 0; // read from FieldState's callers (common/field_id.h)
constexpr size_t kStateEdit = 0x10;
using CloseKeyboardFn = void (*)(void*, uint32_t);
CloseKeyboardFn g_closeKeyboard = nullptr;
uint8_t* g_findEditState = nullptr;
uint8_t* g_findEditOwner = nullptr;
Dialog* g_drawing = nullptr; // the Find dialog while it draws
EndWidgetFn g_originalEnd = nullptr;
BeginLabelFn g_beginLabel = nullptr;
EndLabelFn g_endLabel = nullptr;
BeginLabelFn g_originalLineLabel = nullptr; // the dialog's own calls to BeginLabel, redirected (HookLines)
void* g_afterButtons = nullptr; // return address of the dialog's "end the button row" call
size_t kAssetSmallText = 0;
size_t kAssetBoxInnerGlow = 0;
size_t kAssetGlowBoxSmall = 0;
size_t kAssetBoxTicked = 0;
size_t kAssetBoxEmpty = 0;
size_t kAssetRoundedBox = 0;
size_t kAssetStorageIcon = 0;
constexpr uint32_t kHintColour = 0xffc8c8c8;
constexpr float kHintAlpha = 0.6f;

size_t kAssetMarkerFill = 0;
size_t kAssetMarkerOutline = 0;
size_t kAssetMarkerIcon = 0;
size_t kAssetMarkerFillColour = 0;
constexpr size_t kLocaCancel = 0x2110;
// FbUiPrimitives (assets + 0xd3d0): circle +0x00, circleOutline +0x10, circleSoftGlow +0x20,
// ringSoftGlow +0x30, triangle +0x50 (the menu arrow, 0xd2a0), gradients +0xa0.
size_t kAssetSoftGlow = 0;
size_t kAssetRingGlow = 0;

uint8_t* Assets()
{
    void* g = *g_root;
    return g ? *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(g) + 200) : nullptr;
}

uint64_t Pack(float x, float y)
{
    uint64_t v;
    float xy[2] = {x, y};
    memcpy(&v, xy, 8);
    return v;
}

// Widget: 0x80 bytes of the game's widget state; the handle is at +8.
struct Widget {
    alignas(16) uint8_t raw[0x80] = {};
    uint8_t* Handle() { return *reinterpret_cast<uint8_t**>(raw + 8); }
};

using find_layout::F; // every game value (layout_table.cpp)

// A function from the layout table (missing ones are logged there).
template <class T> bool Find(T& out, uint8_t* found)
{
    out = reinterpret_cast<T>(found);
    return out != nullptr;
}

uint32_t Fnv1a32(const uint8_t* p, size_t n)
{
    uint32_t h = 0x811c9dc5u;
    for (size_t i = 0; i < n; ++i)
        h = (h ^ p[i]) * 0x1000193u;
    return h;
}

struct PendingText {
    bool set = false;
    std::string text;
};
PendingText g_pending;

uint8_t* FieldStateHookBody(void* field, uint64_t id, uint32_t create);
uint8_t* FieldStateHook(void* field, uint64_t id, uint32_t create)
{
    hot::Lease lease;
    if (!lease) return g_originalFieldState(field, id, create);
    return FieldStateHookBody(field, id, create);
}
void DrawHighlights(Dialog* d, void* widget);
bool g_barsDrawn = false; // this frame's highlight bars are drawn (FieldState runs twice a frame)

// Where the dialog's field and button row were laid out (UI units {x, y, w, h}); the lines
// between them are the suggestions, picked with the mouse.
float g_fieldRect[4] = {};
float g_rowRect[4] = {};

void CopyRect(const void* widget, float out[4])
{
    uint8_t* handle = nullptr;
    hot::Read(static_cast<const uint8_t*>(widget) + 8, &handle, sizeof(handle));
    if (handle)
        hot::Read(handle + 0x114, out, 4 * sizeof(float));
}

uint8_t* FieldStateHookBody(void* field, uint64_t id, uint32_t create)
{
    uint8_t* state = g_originalFieldState(field, id, create);
    if (g_drawing && id == g_textFieldId && state) {
        g_findEditState = state;
        auto root = static_cast<uint8_t*>(G());
        g_findEditOwner = root ? *reinterpret_cast<uint8_t**>(root + 0xd0) : nullptr;
    }
    if (g_drawing && id == g_textFieldId && field) {
        CopyRect(field, g_fieldRect);
        // The lines come after the field: bars drawn now sit behind their text (positions are
        // last frame's, as the lines do not move between frames).
        if (!g_barsDrawn) {
            g_barsDrawn = true;
            DrawHighlights(g_drawing, field);
        }
    }
    if (g_drawing && g_pending.set && id == g_textFieldId && state && g_setEditText) {
        g_pending.set = false;
        struct {
            const char* ptr;
            size_t len;
        } utf8{g_pending.text.c_str(), g_pending.text.size()};
        uint64_t result = 0;
        __try {
            g_setEditText(&result, state + kStateEdit, &utf8);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            g_setEditText = nullptr;
            Log("dialog: could not set the field's text; Tab only selects from now on");
        }
    }
    return state;
}

// Where the game laid out each of the dialog's lines, noted as it draws them.
list_rows::Rect g_lineRects[list_rows::kMax] = {};
int g_lineCount = 0;
void NoteLine(Dialog* d, const uint8_t* label, const Text* text);

void LineLabelHook(uint8_t* label, const Text* text, const uint8_t* style, uint8_t flag)
{
    hot::Lease lease;
    g_originalLineLabel(label, text, style, flag);
    if (lease && g_drawing && text)
        NoteLine(g_drawing, label, text);
}

// The dialog draws its title, the empty field's hint and each line as a label: its own calls are redirected, no others.
// Without this the rows are split evenly, as they were up to 1.2.27.
void HookLines(const uint8_t* beginLabel)
{
    auto* dialog = reinterpret_cast<uint8_t*>(g_dialog);
    std::vector<uint8_t> code(0x2000); // the dialog is 0xfc0 bytes long (2026-11-04)
    hot::Read(dialog, code.data(), code.size());
    int calls = 0, redirected = 0;
    for (size_t i = 0; i + 5 <= code.size(); ++i) {
        int32_t d;
        memcpy(&d, &code[i + 1], 4);
        if (code[i] != 0xE8 || dialog + i + 5 + d != beginLabel || FunctionStart(dialog + i) != dialog)
            continue;
        ++calls;
        void* previous = RedirectCall(dialog + i, reinterpret_cast<void*>(&LineLabelHook));
        if (previous && !g_originalLineLabel)
            g_originalLineLabel = reinterpret_cast<BeginLabelFn>(previous);
        redirected += previous != nullptr;
    }
    Log("dialog: %d of the dialog's %d labels redirected%s", redirected, calls, redirected ? "" : "; rows with a wrapped line are not followed");
}

void DrawHint(Dialog* d);
void DrawScroll(Dialog* d, void* widget);

void EndWidgetHookBody(void* widget);
// The dialog's "end the button row" call, redirected (only that call).
void EndWidgetHook(void* widget)
{
    hot::Lease lease;
    if (!lease) return g_originalEnd(widget);
    EndWidgetHookBody(widget);
}
void EndWidgetHookBody(void* widget)
{
    g_originalEnd(widget);
    if (g_drawing) {
        CopyRect(widget, g_rowRect);
        DrawScroll(g_drawing, widget);
        DrawHint(g_drawing);
    }
}

// The text dialog's own calls to FieldState go through FieldStateHook: neither FieldState nor the
// game's other calls to it are patched (XHL's mod loader looks up FieldState by its bytes and
// checks that the text widget's call still leads there). They all call the same function, so
// the first redirect's answer serves them all.
bool HookFieldState(uint8_t* start)
{
    uint8_t* all[64];
    uint8_t* calls[64];
    int found = CallsTo(start, all, 64), n = 0;
    for (int i = 0; i < found; ++i)
        if (g_dialog && FunctionStart(all[i]) == reinterpret_cast<uint8_t*>(g_dialog))
            calls[n++] = all[i];
    if (!fieldid::OfCalls(all, found, hot::Read, g_textFieldId))
        Log("dialog: the text field id was not found: results cannot be clicked and the keyboard may stay taken");
    int redirected = 0;
    for (int i = 0; i < n; ++i) {
        void* previous = RedirectCall(calls[i], reinterpret_cast<void*>(&FieldStateHook));
        if (previous && !g_originalFieldState)
            g_originalFieldState = reinterpret_cast<FieldStateFn>(previous);
        redirected += previous != nullptr;
    }
    Log("dialog: %d of the dialog's %d text field state calls redirected (%d calls in all)", redirected, n, found);
    if (redirected && redirected < n)
        Log("dialog: some text field state calls could not be redirected; Tab may not fill in the field everywhere");
    return g_originalFieldState != nullptr && redirected == n;
}

} // namespace

Text MakeText(const char* utf8)
{
    Text t{utf8, strlen(utf8), 0xcbf29ce484222325ull};
    for (size_t i = 0; i < t.len; ++i)
        t.hash = (t.hash ^ static_cast<uint8_t>(utf8[i])) * 0x100000001b3ull;
    return t;
}

std::string LocaKey(const uint8_t* key16)
{
    Text t = MakeText("");
    g_locaText(&t, Fnv1a32(key16, 16));
    return std::string(t.utf8 ? t.utf8 : "", t.utf8 ? t.len : 0);
}

std::string LocaId(uint32_t id)
{
    Text t = MakeText("");
    if (id && g_locaText)
        g_locaText(&t, id);
    return std::string(t.utf8 ? t.utf8 : "", t.utf8 ? t.len : 0);
}

Text Loca(size_t offset)
{
    Text t = MakeText("");
    uint8_t* assets = Assets();
    if (assets)
        g_locaText(&t, Fnv1a32(assets + offset, 16));
    return t;
}

// --- item icons that light up ---
//
// Item icons are images (ItemInfo + 0x56c, a 16-byte UiImageReference) turned into an image id
// by Image() and drawn by DrawImage(widget, rect, &id, &colour), a thunk to
// 14118ca30 DrawImageReal(widget, rect, u32 id, u64 colour). Image() is hooked to learn which
// ids are the wanted items' icons; DrawImageReal is hooked to draw a soft glow behind them and
// a ring over them, in the same rect, while lighting is on.
// Inventory icons are not drawn from that reference, though: an inventory slot is drawn by
// 140bf4180 doItemSlot(slot, style, ..), *slot -> slot data, its + 8 the item id (0: empty); it
// draws the slot background (140d63540 renderItemSlotBackground) and the item. It is hooked: while it
// draws a wanted item, the slot's first image (its background) is followed by the game's own
// nine-slice glow boxes (FbUiPrimitives boxInnerGlow +0x120, glowBoxSmall +0x140) in gold,
// drawn with 140a3a1b0 DrawNineSlice(widget, rect{x, y, w, h}, ref, &borders[4], colour).
namespace {

using DrawRealFn = void (*)(void* widget, const float* rect, uint32_t id, uint64_t colour);
using SlotFn = void (*)(uint8_t** slot, void* style, void* extra);
using NineSliceFn = void (*)(void* widget, const float* rect, const void* ref, const float* borders, uint64_t colour);
SlotFn g_originalSlot = nullptr;
NineSliceFn g_nineSlice = nullptr;
std::vector<uint32_t> g_slotItems; // the wanted items, by id
bool g_inWantedSlot = false;        // DrawItemSlot is drawing a wanted item
bool g_slotLit = false;             // ...and its highlight is drawn
int g_slotCalls = 0, g_slotWanted = 0, g_slotDraws = 0; // diagnostics while lighting is on
uint32_t g_slotSeen[8] = {};
std::vector<uint32_t> g_slotIds; // diagnostics: distinct item ids the slots showed
ImageFn g_originalImage = nullptr;
DrawRealFn g_originalDrawReal = nullptr;
std::vector<std::array<uint8_t, 16>> g_iconRefs; // the wanted items' icon references
std::vector<uint32_t> g_iconIds;                 // their image ids, as learned
float g_iconAlpha = 0.0f;                        // 0: off
uint32_t g_iconColour = 0;
bool g_inIconDraw = false;
int g_iconHits = 0;

uint32_t* ImageHookBody(void* ctx, void* tmp, const void* ref);
uint32_t* ImageHook(void* ctx, void* tmp, const void* ref)
{
    hot::Lease lease;
    if (!lease) return g_originalImage(ctx, tmp, ref);
    return ImageHookBody(ctx, tmp, ref);
}
uint32_t* ImageHookBody(void* ctx, void* tmp, const void* ref)
{
    uint32_t* id = g_originalImage(ctx, tmp, ref);
    if (!g_iconRefs.empty() && id && ref) {
        for (const auto& want : g_iconRefs) {
            if (memcmp(ref, want.data(), 16) == 0) {
                if (std::find(g_iconIds.begin(), g_iconIds.end(), *id) == g_iconIds.end() && g_iconIds.size() < 256)
                    g_iconIds.push_back(*id);
                break;
            }
        }
    }
    return id;
}

uint32_t AssetImage(size_t offset)
{
    uint8_t* assets = Assets();
    if (!assets)
        return 0;
    alignas(16) uint8_t tmp[16];
    uint32_t* id = g_image(g_uiCtx(), tmp, assets + offset);
    return id ? *id : 0;
}

uint64_t Colour(uint32_t rgba, float alpha)
{
    struct {
        uint32_t rgba;
        float alpha;
    } c{rgba, alpha};
    uint64_t v;
    memcpy(&v, &c, 8);
    return v;
}

void DrawRealHookBody(void* widget, const float* rect, uint32_t id, uint64_t colour);
// Diagnostics: which code draws images during one traced frame (offsets into the exe).
bool g_tracing = false;
struct TraceSite {
    uintptr_t site;
    int count;
    float w, h;
};
TraceSite g_trace[96];
int g_traceSites = 0;

// The first return address on the stack inside the game exe (hooks and the loader's chain sit in between).
uintptr_t ExeCaller(void** from)
{
    auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    uintptr_t end = base + nt->OptionalHeader.SizeOfImage;
    for (int i = 0; i < 96; ++i) {
        auto v = reinterpret_cast<uintptr_t>(from[i]);
        if (v < base + 0x1000 + 6 || v >= end)
            continue;
        auto* c = reinterpret_cast<const uint8_t*>(v);
        bool call = false;
        __try {
            call = c[-5] == 0xE8 || (c[-6] == 0xFF && c[-5] == 0x15) || (c[-2] == 0xFF && (c[-1] & 0xF8) == 0xD0) || (c[-3] == 0xFF && (c[-2] & 0x38) == 0x10);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            call = false;
        }
        if (call)
            return v - base;
    }
    return 0;
}

void TraceDraw(void** from, const float* rect)
{
    uintptr_t site = ExeCaller(from);
    for (int i = 0; i < g_traceSites; ++i) {
        if (g_trace[i].site == site) {
            ++g_trace[i].count;
            return;
        }
    }
    if (g_traceSites < 96)
        g_trace[g_traceSites++] = {site, 1, rect ? rect[2] : 0.0f, rect ? rect[3] : 0.0f};
}

void DrawRealHook(void* widget, const float* rect, uint32_t id, uint64_t colour)
{
    hot::Lease lease;
    if (!lease) return g_originalDrawReal(widget, rect, id, colour);
    if (g_tracing)
        TraceDraw(static_cast<void**>(_AddressOfReturnAddress()), rect);
    DrawRealHookBody(widget, rect, id, colour);
}
// The highlight of a wanted item's slot, over its background.
void DrawSlotHighlight(void* widget, const float* rect)
{
    uint8_t* assets = Assets();
    if (!assets || !g_nineSlice)
        return;
    float w = rect[2], h = rect[3];
    if (!(w > 4.0f && h > 4.0f) || w > 1000.0f || h > 1000.0f)
        return;
    float b = (w < h ? w : h) * 0.3f;
    float borders[4] = {b, b, b, b};
    // outer glow, a little larger than the slot
    float grow = (w < h ? w : h) * 0.18f;
    float outer[4] = {rect[0] - grow, rect[1] - grow, w + 2 * grow, h + 2 * grow};
    float ob = b + grow;
    float outerBorders[4] = {ob, ob, ob, ob};
    g_nineSlice(widget, outer, assets + kAssetGlowBoxSmall, outerBorders, Colour(g_iconColour, g_iconAlpha));
    g_nineSlice(widget, rect, assets + kAssetBoxInnerGlow, borders, Colour(g_iconColour, (g_iconAlpha + 1.0f) * 0.5f));
}

void DrawRealHookBody(void* widget, const float* rect, uint32_t id, uint64_t colour)
{
    if (g_inWantedSlot)
        ++g_slotDraws;
    if (g_inWantedSlot && !g_slotLit && !g_inIconDraw) {
        g_slotLit = true;
        g_inIconDraw = true;
        ++g_iconHits;
        g_originalDrawReal(widget, rect, id, colour); // the slot's background
        DrawSlotHighlight(widget, rect);
        g_inIconDraw = false;
        return;
    }
    bool light = g_iconAlpha > 0.0f && !g_inIconDraw && std::find(g_iconIds.begin(), g_iconIds.end(), id) != g_iconIds.end();
    if (!light) {
        g_originalDrawReal(widget, rect, id, colour);
        return;
    }
    g_inIconDraw = true;
    ++g_iconHits;
    uint32_t glow = F.markers ? AssetImage(kAssetSoftGlow) : 0;
    uint32_t ring = F.markers ? AssetImage(kAssetRingGlow) : 0;
    if (glow)
        g_originalDrawReal(widget, rect, glow, Colour(g_iconColour, g_iconAlpha));
    g_originalDrawReal(widget, rect, id, colour);
    if (ring)
        g_originalDrawReal(widget, rect, ring, Colour(g_iconColour, g_iconAlpha * 0.7f));
    g_inIconDraw = false;
}


void SlotHookBody(uint8_t** slot, void* style, void* extra);
void SlotHook(uint8_t** slot, void* style, void* extra)
{
    hot::Lease lease;
    if (!lease) return g_originalSlot(slot, style, extra);
    SlotHookBody(slot, style, extra);
}
void SlotHookBody(uint8_t** slot, void* style, void* extra)
{
    bool wanted = false;
    uint8_t* data = nullptr;
    if (slot)
        hot::Read(slot, &data, sizeof(data));
    if (!g_slotItems.empty() && data) { // counted always, lit only while lighting is on
        uint32_t item = 0;
        hot::Read(data + 8, &item, sizeof(item));
        bool match = item && std::find(g_slotItems.begin(), g_slotItems.end(), item) != g_slotItems.end();
        wanted = match && g_iconAlpha > 0.0f;
        if (g_slotCalls < 8)
            g_slotSeen[g_slotCalls] = item;
        if (item && g_slotIds.size() < 96 && std::find(g_slotIds.begin(), g_slotIds.end(), item) == g_slotIds.end())
            g_slotIds.push_back(item);
        ++g_slotCalls;
        g_slotWanted += match;
    }
    bool outerWanted = g_inWantedSlot, outerLit = g_slotLit;
    g_inWantedSlot = wanted;
    g_slotLit = false;
    g_originalSlot(slot, style, extra);
    g_inWantedSlot = outerWanted;
    g_slotLit = outerLit;
}

// A new hook site is only possible in the first generation (the loader refuses a reload that
// adds one). Optional new hook sites must wait for a restart instead of poisoning a reload.
// Existing managed sites differ from their canonical original bytes.
bool SlotHookAvailable(uint8_t* target) {
    if (!hot::host) return true;
    uint8_t original[13]; hot::Read(target,original,sizeof(original));
    if (memcmp(target,original,sizeof(original)) != 0) return true;
    return hot::host->generation == 1;
}

// Item icons drawn straight into the UI draw list: 140d086a0 DrawItemIcon(G, rect, ItemInfo*, colour) fits the
// icon as a square into rect and draws the item's rendered icon with 1411a7d60 DrawListImage(drawList, rect, image
// id, colour); drawList = GetUiDrawList(*(G + 0x18)). The recipe grid of a crafting window (140c07d20, one cell per
// recipe, its output item at cell + 0x20) draws its items only this way, not through doItemSlot. While lighting is
// on, a found item's icon gets the soft glow behind it and the ring over it, in the same draw list.
using ItemIconFn = uint8_t (*)(void* g, float* rect, uint32_t* info, uint64_t colour);
using DrawListImageFn = void (*)(void* drawList, const float* rect, uint32_t id, uint64_t colour);
using GetDrawListFn = void* (*)(void* ctx);
ItemIconFn g_originalItemIcon = nullptr;
DrawListImageFn g_drawListImage = nullptr;
GetDrawListFn g_getDrawList = nullptr;
// 1411a6f50 DrawListNineSlice(drawList, rect, image id, uv borders (the asset's, at + 0x10), borders, colour)
using DrawListNineSliceFn = void (*)(void* drawList, const float* rect, uint32_t id, const float* uvBorders, const float* borders, uint64_t colour);
DrawListNineSliceFn g_drawListNineSlice = nullptr;

// A nine-slice asset (FbUiPrimitives) around rect, grown by grow on each side, into the draw list.
void DrawListBox(void* drawList, const float* rect, size_t asset, float grow, uint64_t colour)
{
    uint8_t* assets = Assets();
    uint32_t id = AssetImage(asset);
    if (!assets || !id || !g_drawListNineSlice)
        return;
    float w = rect[2], h = rect[3];
    float b = (w < h ? w : h) * 0.3f + grow;
    float box[4] = {rect[0] - grow, rect[1] - grow, w + 2 * grow, h + 2 * grow};
    float borders[4] = {b, b, b, b};
    g_drawListNineSlice(drawList, box, id, reinterpret_cast<const float*>(assets + asset + 0x10), borders, colour);
}
int g_itemIconHits = 0;

uint8_t ItemIconHookBody(void* g, float* rect, uint32_t* info, uint64_t colour);
uint8_t ItemIconHook(void* g, float* rect, uint32_t* info, uint64_t colour)
{
    hot::Lease lease;
    if (!lease) return g_originalItemIcon(g, rect, info, colour);
    return ItemIconHookBody(g, rect, info, colour);
}
uint8_t ItemIconHookBody(void* g, float* rect, uint32_t* info, uint64_t colour)
{
    // In a chest slot (doItemSlot) the slot's own gold box already shows it.
    if (g_iconAlpha <= 0.0f || g_inWantedSlot || g_slotItems.empty() || !info || !rect || !g || !g_drawListImage || !g_getDrawList)
        return g_originalItemIcon(g, rect, info, colour);
    uint32_t id = 0;
    hot::Read(info, &id, sizeof(id));
    if (!id || std::find(g_slotItems.begin(), g_slotItems.end(), id) == g_slotItems.end())
        return g_originalItemIcon(g, rect, info, colour);
    float w = rect[2], h = rect[3];
    float side = w < h ? w : h;
    void* ctx = nullptr;
    hot::Read(static_cast<uint8_t*>(g) + 0x18, &ctx, sizeof(ctx));
    void* drawList = ctx ? g_getDrawList(ctx) : nullptr;
    if (!drawList || !g_drawListNineSlice || !(side > 4.0f) || side > 1000.0f)
        return g_originalItemIcon(g, rect, info, colour);
    // The same gold boxes as a found item's chest slot (DrawSlotHighlight), behind the icon.
    ++g_itemIconHits;
    DrawListBox(drawList, rect, kAssetGlowBoxSmall, side * 0.18f, Colour(g_iconColour, g_iconAlpha));
    DrawListBox(drawList, rect, kAssetBoxInnerGlow, 0.0f, Colour(g_iconColour, (g_iconAlpha + 1.0f) * 0.5f));
    return g_originalItemIcon(g, rect, info, colour);
}

bool HookIcons()
{
    auto* image = reinterpret_cast<uint8_t*>(g_image);
    auto* thunk = reinterpret_cast<uint8_t*>(g_drawImage);
    if (!image || !thunk || thunk[6] != 0xE9)
        return false;
    uint8_t* real = thunk + 11 + *reinterpret_cast<int32_t*>(thunk + 7);
    // DrawImageReal: mov rax, [rcx+8]; mov rcx, [rax+50h]; mov rcx, [rcx+18h] (12 bytes)
    static const uint8_t kReal[] = {0x48, 0x8B, 0x41, 0x08, 0x48, 0x8B, 0x48, 0x50, 0x48, 0x8B, 0x49, 0x18};
    if (!hot::Equal(real, kReal, sizeof(kReal)) || IsAbsJumpPatch(image))
        return false;
    // Image: mov [rsp+8], rbx; mov [rsp+10h], rsi; push rdi; sub rsp, 60h (15 bytes)
    g_originalImage = reinterpret_cast<ImageFn>(InstallHook(image, reinterpret_cast<void*>(&ImageHook), 15));
    if (!g_originalImage)
        return false;
    g_image = g_originalImage; // Find's own images skip the hook
    g_originalDrawReal = reinterpret_cast<DrawRealFn>(InstallHook(real, reinterpret_cast<void*>(&DrawRealHook), 12));
    if (!g_originalDrawReal)
        return false;
    // doItemSlot: mov rax, rsp; push rbp; push r15; lea rbp, [rax-228h] (13 bytes)
    uint8_t* slot = F.slots ? F.slot : nullptr;
    g_nineSlice = reinterpret_cast<NineSliceFn>(F.nineSlice);
    if (slot && g_nineSlice && !IsAbsJumpPatch(slot) && SlotHookAvailable(slot))
        g_originalSlot = reinterpret_cast<SlotFn>(InstallHook(slot, reinterpret_cast<void*>(&SlotHook), 13));
    if (!g_originalSlot)
        Log("signatures: item slot %p, nine-slice %p - found items in a chest are not boxed", slot,
            reinterpret_cast<void*>(g_nineSlice));
    // DrawItemIcon: mov [rsp+10h], rbx; mov [rsp+20h], rbp; push rdi; sub rsp, 50h (15 bytes)
    uint8_t* itemIcon = F.crafting ? F.drawItemIcon : nullptr;
    g_drawListImage = reinterpret_cast<DrawListImageFn>(F.drawListImage);
    g_getDrawList = reinterpret_cast<GetDrawListFn>(F.getDrawList);
    g_drawListNineSlice = reinterpret_cast<DrawListNineSliceFn>(F.drawListNineSlice);
    if (itemIcon && g_drawListImage && g_getDrawList && SlotHookAvailable(itemIcon))
        g_originalItemIcon = reinterpret_cast<ItemIconFn>(InstallHookChained(itemIcon, reinterpret_cast<void*>(&ItemIconHook), 15));
    if (!g_originalItemIcon)
        Log("signatures: item icon %p, draw list image %p, draw list %p - found items in a crafting window do not light up",
            itemIcon, reinterpret_cast<void*>(g_drawListImage), reinterpret_cast<void*>(g_getDrawList));
    return true;
}

} // namespace

void TraceDraws(bool on)
{
    if (on) {
        g_traceSites = 0;
        g_tracing = true;
        return;
    }
    g_tracing = false;
    std::string line;
    for (int i = 0; i < g_traceSites; ++i) {
        char buf[64];
        _snprintf_s(buf, _TRUNCATE, " +%llx x%d (%.0fx%.0f)", static_cast<unsigned long long>(g_trace[i].site), g_trace[i].count,
                    g_trace[i].w, g_trace[i].h);
        line += buf;
        if (line.size() > 900) {
            Log("draw sites:%s", line.c_str());
            line.clear();
        }
    }
    Log("draw sites:%s (%d sites)", line.c_str(), g_traceSites);
}

void SetSlotTargets(const std::vector<uint32_t>& items)
{
    g_slotItems = items;
}

void SetIconTargets(const std::vector<std::array<uint8_t, 16>>& refs)
{
    g_iconRefs = refs;
    g_iconIds.clear();
}

void LightIcons(uint32_t colour, float alpha)
{
    g_iconColour = colour;
    g_iconAlpha = g_originalDrawReal ? alpha : 0.0f;
}

int IconIdsLearned()
{
    return static_cast<int>(g_iconIds.size());
}

std::vector<uint32_t> TakeSlotIds()
{
    std::vector<uint32_t> ids;
    ids.swap(g_slotIds);
    return ids;
}

void LogSlotDiagnostics()
{
    Log("slots: %d drawn, %d match, %d images in lit slots; wanted %u (%d ids), seen %u %u %u %u %u %u %u %u",
        g_slotCalls, g_slotWanted, g_slotDraws, g_slotItems.empty() ? 0u : g_slotItems[0], static_cast<int>(g_slotItems.size()),
        g_slotSeen[0], g_slotSeen[1], g_slotSeen[2], g_slotSeen[3], g_slotSeen[4], g_slotSeen[5], g_slotSeen[6], g_slotSeen[7]);
    g_slotCalls = g_slotWanted = g_slotDraws = 0;
    memset(g_slotSeen, 0, sizeof(g_slotSeen));
}

int TakeIconHits()
{
    int n = g_iconHits;
    g_iconHits = 0;
    return n;
}

bool Init()
{
    bool ok = true;
    // Every function and value from the layout table (layout_table.cpp): the search needs all of these.
    g_root = F.g;
    ok &= F.search && g_root != nullptr;
    ok &= Find(g_project, F.project);
    ok &= Find(g_begin, F.begin);
    ok &= Find(g_end, F.end);
    ok &= Find(g_setSize, F.setSize);
    ok &= Find(g_uiCtx, F.uiCtx);
    ok &= Find(g_image, F.image);
    ok &= Find(g_drawImage, F.drawImage);
    // TextDialog: the function holding the code right after its prologue (sub rsp; save a register; lea rdx,[rcx+0x20]).
    ok &= Find(g_dialog, F.dialog);
    ok &= Find(g_dialogInit, F.dialogInit);
    // LocaText by the code after its first 18 bytes (Creative Mode hooks it; Find only calls it, through that hook).
    ok &= Find(g_locaText, F.locaText);
    g_closeKeyboard = F.keys ? reinterpret_cast<CloseKeyboardFn>(F.closeKeyboard) : nullptr;
    // Optional: item icons that light up (see HighlightIcons).
    if (!F.icons || !HookIcons())
        Log("signatures: image/draw - found items in an open chest do not light up");
    // Optional: the small hint line under the buttons.
    g_beginLabel = F.hintLine ? reinterpret_cast<BeginLabelFn>(F.beginLabel) : nullptr;
    g_endLabel = reinterpret_cast<EndLabelFn>(F.endLabel);
    // The dialog's "lea rcx,[rbp+x]; call EndWidget" after its button row (rowEnd + 4 is the call).
    uint8_t* rowEnd = F.hintLine ? F.rowEnd : nullptr;
    int32_t rowEndRel = 0; // the call as it was before the loader's redirect (a reload sees it otherwise)
    if (rowEnd)
        hot::Read(rowEnd + 5, &rowEndRel, sizeof(rowEndRel));
    uint8_t* rowEndTarget = rowEnd ? rowEnd + 9 + rowEndRel : nullptr;
    if (g_beginLabel && g_endLabel && g_end && rowEndTarget == reinterpret_cast<uint8_t*>(g_end)) {
        g_afterButtons = rowEnd + 9;
        // Only the dialog's own "call EndWidget" (rowEnd + 4); Find's own widgets call g_end.
        g_originalEnd = reinterpret_cast<EndWidgetFn>(RedirectCall(rowEnd + 4, reinterpret_cast<void*>(&EndWidgetHook)));
    }
    if (!g_originalEnd) {
        g_beginLabel = nullptr;
        Log("signatures: label %p/%p, button row %p - no hint line under the buttons",
            reinterpret_cast<void*>(g_beginLabel), reinterpret_cast<void*>(g_endLabel), rowEnd);
    }
    if (g_beginLabel)
        HookLines(F.beginLabel);
    // Optional: without these Tab still selects, but cannot fill in the field.
    auto* fieldState = F.tabFill ? F.fieldState : nullptr;
    g_setEditText = reinterpret_cast<SetEditTextFn>(F.setEditText);
    if (!fieldState || !g_setEditText || !HookFieldState(fieldState)) {
        g_setEditText = nullptr;
        Log("signatures: text field state %p, set text %p - Tab cannot fill in the field", fieldState,
            reinterpret_cast<void*>(g_setEditText));
    }
    return ok;
}

void* G()
{
    return g_root ? *g_root : nullptr;
}

// The client's view matrix (+0x1d20 in the build of 2026-11-04), its projection 0x40 after it.
size_t ClientViewOffset()
{
    return F.clientView; // 0: missing (the glow is off then)
}

// UI bundle offsets from the game's type reflection (reflect.h); the literals are the build of 2026-11-04.
void ReadAssetLayout()
{
    kAssetSmallText = F.assetSmallText;
    kAssetMarkerFill = F.assetMarkerFill;
    kAssetMarkerOutline = F.assetMarkerOutline;
    kAssetMarkerIcon = F.assetMarkerIcon;
    kAssetMarkerFillColour = F.assetMarkerFillColour;
    kAssetSoftGlow = F.assetSoftGlow;
    kAssetRingGlow = F.assetRingGlow;
    kAssetBoxInnerGlow = F.assetBoxInnerGlow;
    kAssetGlowBoxSmall = F.assetGlowBoxSmall;
    kAssetBoxTicked = F.assetBoxTicked;
    kAssetBoxEmpty = F.assetBoxEmpty;
    kAssetRoundedBox = F.assetRoundedBox;
    kAssetStorageIcon = F.assetStorageIcon;
}

void* Client()
{
    auto* g = static_cast<uint8_t*>(G());
    if (!g)
        return nullptr;
    auto** ui = *reinterpret_cast<uint8_t***>(g + 0xd0);
    if (!ui || !*ui)
        return nullptr;
    return *reinterpret_cast<void**>(*ui + 0x38);
}

bool CaptureProjection(ProjectionFrame& frame) {
    auto* root=static_cast<uint8_t*>(G());auto* client=static_cast<uint8_t*>(Client());
    if(!root||!client)return false;
    auto* window=*reinterpret_cast<uint8_t**>(root+0x10);if(!window)return false;
    memcpy(frame.view,client+ClientViewOffset(),sizeof(frame.view));
    memcpy(frame.projection,client+ClientViewOffset()+0x40,sizeof(frame.projection));
    memcpy(frame.viewport,window+0x18,sizeof(frame.viewport));
    return frame.viewport[2]>=1 && frame.viewport[3]>=1;
}

bool Project(const float world[3], float& x, float& y, float* depth)
{
    auto* client = static_cast<uint8_t*>(Client());
    if (!client)
        return false;
    alignas(16) float out[8] = {};
    alignas(16) uint8_t clamp[0x20] = {}; // no clamping to the screen edge
    if (!g_project(G(), out, client + ClientViewOffset(), client + ClientViewOffset() + 0x40, world, clamp))
        return false;
    x = out[0];
    y = out[1];
    // Same view-space Z used by the native Project function (before divide).
    if(depth) {
        const float* view=reinterpret_cast<const float*>(client+ClientViewOffset());
        *depth=world[0]*view[2]+world[1]*view[6]+world[2]*view[10]+view[14];
    }
    return x != 0.0f || y != 0.0f;
}

// Native white-texture fallback, submitted inside the existing spatial HUD window.
// Each strip is owned by this frame; no renderer instance or retained callback.
void DrawSolids(const SolidRect* rects, size_t count, uint32_t colour, float alpha)
{
    if (!G() || !g_originalDrawReal || !count || count>65536) return;
    Widget widget; g_begin(widget.raw,0);
    for (size_t i=0;i<count;++i) {
        const auto& r=rects[i];
        if (r.w>0 && r.h>0) g_originalDrawReal(widget.raw,&r.x,0,Colour((colour&0x00ffffffu)|(static_cast<uint32_t>((colour>>24)*(std::max)(0.f,(std::min)(1.f,alpha)))<<24),1.f));
    }
    g_end(widget.raw);
}

static minimap_layer::Saved g_underMinimap;

void BeginUnderMinimap()
{
    __try {
        auto* g = static_cast<uint8_t*>(G());
        void* ctx = g ? *reinterpret_cast<void**>(g + 0x18) : nullptr;
        const auto* window = g ? *reinterpret_cast<uint8_t**>(g + 0x10) : nullptr;
        const bool under = window && minimap_layer::Begin(ctx, *reinterpret_cast<const uint32_t*>(window + 0x44), g_underMinimap);
        static int was = -1;
        if (ctx && *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(ctx) + 8) == 4u && was != int(under)) {
            was = under;
            DevLog("marks: %s", under ? "under the map mod's minimap" : "on the HUD's own layer (no minimap)");
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        EndUnderMinimap();
    }
}

void EndUnderMinimap()
{
    __try {
        minimap_layer::End(g_underMinimap);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_underMinimap = {};
    }
}

void DrawMarker(float x, float y, float alpha)
{
    uint8_t* assets = F.markers ? Assets() : nullptr;
    if (!assets)
        return;
    Widget anchor;
    g_begin(anchor.raw, 0);
    *reinterpret_cast<uint64_t*>(anchor.Handle() + 0x70) = Pack(x, y);

    Widget icon;
    g_begin(icon.raw, 0);
    g_setSize(icon.Handle(), Pack(32.0f, 32.0f));
    *reinterpret_cast<uint64_t*>(icon.Handle() + 0x70) = Pack(-16.0f, -16.0f);
    float rect[4];
    memcpy(rect, icon.Handle() + 0x114, sizeof(rect));

    struct Colour {
        uint32_t rgba;
        float alpha;
    };
    Colour fill;
    memcpy(&fill, assets + kAssetMarkerFillColour, sizeof(fill));
    fill.alpha *= alpha;
    Colour outline{0xcd000000u, alpha};
    Colour white{0xffffffffu, alpha};
    void* ctx = g_uiCtx();
    alignas(16) uint8_t tmp[16];
    uint64_t c;
    memcpy(&c, &fill, 8);
    g_drawImage(icon.raw, rect, g_image(ctx, tmp, assets + kAssetMarkerFill), &c);
    memcpy(&c, &outline, 8);
    g_drawImage(icon.raw, rect, g_image(ctx, tmp, assets + kAssetMarkerOutline), &c);
    memcpy(&c, &white, 8);
    g_drawImage(icon.raw, rect, g_image(ctx, tmp, assets + kAssetMarkerIcon), &c);
    g_end(icon.raw);
    g_end(anchor.raw);
}

void DrawGlow(float x, float y, float radius, uint32_t colour, float alpha, bool ring)
{
    uint8_t* assets = F.markers ? Assets() : nullptr;
    if (!assets || radius <= 0.0f)
        return;
    Widget anchor;
    g_begin(anchor.raw, 0);
    *reinterpret_cast<uint64_t*>(anchor.Handle() + 0x70) = Pack(x, y);
    Widget glow;
    g_begin(glow.raw, 0);
    g_setSize(glow.Handle(), Pack(2.0f * radius, 2.0f * radius));
    *reinterpret_cast<uint64_t*>(glow.Handle() + 0x70) = Pack(-radius, -radius);
    float rect[4];
    memcpy(rect, glow.Handle() + 0x114, sizeof(rect));
    struct {
        uint32_t rgba;
        float alpha;
    } c{colour, alpha};
    uint64_t packed;
    memcpy(&packed, &c, 8);
    alignas(16) uint8_t tmp[16];
    g_drawImage(glow.raw, rect, g_image(g_uiCtx(), tmp, assets + (ring ? kAssetRingGlow : kAssetSoftGlow)), &packed);
    g_end(glow.raw);
    g_end(anchor.raw);
}

struct TextSlice {
    char* ptr;
    size_t len;
    size_t cap;
    void* grow;
    void* growContext;
};

struct Dialog;
namespace {
void DrawHintLabel(const Text& text);
}

struct Dialog {
    alignas(16) uint8_t desc[0x400];
    alignas(16) uint8_t confirm[0x100];
    alignas(16) uint8_t cancel[0x100];
    TextSlice text;
    char buffer[64];
    Text title;
    Text confirmLabel;
    std::string lineStore[8];
    Text lines[8];
    std::string hintStore;
    Text hint{};
    int scrollFirst = 0, scrollVisible = 0, scrollTotal = 0; // the list's scroll position
    int selectedLine = -1, hoverLine = -1, shownLines = 0;   // bars behind lines (0-based, shown)
    uint32_t tints[8] = {};                                   // per shown line: 0xAABBGGRR, 0: none
    // Keep new fields here, at the end: The Worst Map Mod uses Find's dialog and writes the fields above by offset.
    std::vector<DialogTip> tips;
    // SetDialogCheckbox: the game's checkbox after the tips, with its key and label.
    bool checkShown = false, checkOn = false;
    std::string checkLabel;
    greeneye::input::Binding checkBinding{};
    float checkRect[4] = {}; // where it was drawn, for clicks
    bool scrollHot = false;  // the scroll bar is under the mouse or held
};

namespace {

// One of the game's UI textures (assets + offset) at (x, y) in full-screen UI units, w x h, on a layer
// of its own just over the game's text dialog, as the tips are drawn.
bool DrawImageAt(float x, float y, float w, float h, size_t asset, uint32_t rgba, float alpha, const char* name)
{
    uint8_t* assets = Assets();
    auto& n = greeneye::hints::Game();
    if (!assets || !n.beginLayer || !n.endLayer || !n.named || !n.end || !g_begin || !g_end || !g_drawImage)
        return false;
    __try {
        alignas(16) uint8_t layer[0x400]{};
        const auto layerName = greeneye::hints::MakeText(name);
        n.beginLayer(layer, &layerName, 1, 0x17, -1, 0);
        alignas(16) uint8_t root[0x80]{};
        n.named(root, &layerName);
        Widget icon;
        g_begin(icon.raw, 0);
        if (uint8_t* node = icon.Handle()) {
            *reinterpret_cast<uint16_t*>(node + 0x6e) = 0x0101;
            *reinterpret_cast<uint64_t*>(node + 0x70) = Pack(x, y);
            g_setSize(node, Pack(w, h));
            float rect[4];
            memcpy(rect, node + 0x114, sizeof(rect));
            uint64_t c = Colour(rgba, alpha);
            alignas(16) uint8_t tmp[16];
            g_drawImage(icon.raw, rect, g_image(g_uiCtx(), tmp, assets + asset), &c);
        }
        g_end(icon.raw);
        n.end(root);
        n.endLayer(layer);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

constexpr float kHintLine = 30.0f; // the hint line's height: the tips go under it when it has text
constexpr uint32_t kCheckLabelColour = 0xffe6e6e6; // the tips' labels
// Text in the game's small style at (x, y) in full-screen UI units (its top left), on a layer of its own
// just over the game's text dialog, in the tips' colour.
bool DrawLabelAt(float x, float y, const char* utf8, const char* name)
{
    uint8_t* assets = Assets();
    auto& n = greeneye::hints::Game();
    if (!assets || !n.beginLayer || !n.endLayer || !n.named || !n.end || !g_begin || !g_end || !g_beginLabel || !g_endLabel)
        return false;
    __try {
        alignas(16) uint8_t layer[0x400]{};
        const auto layerName = greeneye::hints::MakeText(name);
        n.beginLayer(layer, &layerName, 1, 0x17, -1, 0);
        alignas(16) uint8_t root[0x80]{};
        n.named(root, &layerName);
        Widget anchor;
        g_begin(anchor.raw, 0);
        if (uint8_t* node = anchor.Handle()) {
            *reinterpret_cast<uint16_t*>(node + 0x6e) = 0x0101;
            *reinterpret_cast<uint64_t*>(node + 0x70) = Pack(x, y);
        }
        const Text text = MakeText(utf8);
        alignas(16) uint8_t label[0x400] = {};
        g_beginLabel(label, &text, assets + kAssetSmallText, 0);
        *reinterpret_cast<uint32_t*>(label + 0xb0) = kCheckLabelColour;
        *reinterpret_cast<float*>(label + 0xb4) = 1.0f;
        g_endLabel(label);
        g_end(anchor.raw);
        n.end(root);
        n.endLayer(layer);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The game's generic icons (FbUiIcons + 0x00): fulfilled is a ticked box, unfulfilled an empty one.
constexpr float kCheckLabelDy = 0.0f;  // the label's top from the box's
constexpr float kCheckBoxDy = -2.0f;  // the box's top from the tips' y

// The tips sit in the room a blank hint line keeps, side by side and centred, then the checkbox. Widths
// are close to what the game draws: the icon, its gap, and the label's letters.
void DrawTips(Dialog* d)
{
    // A blank hint line keeps the room under the buttons; the tips go there. With a hint text too (the map mod's Find
    // box writes its status line there: "483 matches", "Exact match hides 4 results."), the hint line shows it and a
    // second, blank line keeps the room for the tips under it.
    static const Text blank = MakeText(" ");
    static std::string withHint;
    static Text withHintText{};
    // Find's own dialog sets its key hints there (SetDialogHint, kept in hintStore); the tips stand for them. The map
    // writes the field itself (Dialog + 0x878), so hintStore stays empty.
    const bool hasHint = d->hint.len != 0 && d->hint.utf8 && d->hintStore.empty();
    if (hasHint) {
        std::string want(d->hint.utf8, d->hint.len);
        want += "\n ";
        if (want != withHint) {
            withHint = want;
            withHintText = MakeText(withHint.c_str());
        }
        DrawHintLabel(withHintText);
    } else {
        DrawHintLabel(blank);
    }
    float rect[4];
    std::memcpy(rect, g_rowRect, sizeof(rect));
    if (rect[2] < 10.0f)
        return; // no layout yet: the next frame has it
    constexpr float kIcon = 26.0f, kCap = 44.0f, kLetter = 11.5f;
    constexpr float kBox = 30.0f, kBoxGap = 8.0f;
    auto letters = [](const std::string& t) { // characters, not bytes
        float n = 0;
        for (unsigned char c : t)
            n += (c & 0xC0) != 0x80 ? 1.0f : 0.0f;
        return n;
    };
    const bool pad = greeneye::hints::PadInUse();
    const bool checkKey = d->checkShown && pad && greeneye::hints::ShowsOn(d->checkBinding, pad); // a mouse clicks it
    float content = 0.0f;
    int gaps = 0;
    for (const DialogTip& tip : d->tips) {
        content += kCap + kLetter * letters(tip.label);
        ++gaps;
    }
    const float checkWidth = kBox + kBoxGap + (checkKey ? kCap : 0.0f) + kLetter * letters(d->checkLabel);
    if (d->checkShown) {
        content += checkWidth;
        ++gaps;
    }
    gaps = gaps > 0 ? gaps - 1 : 0;
    constexpr float kBetween = 26.0f, kBeforeBox = 40.0f;
    const float total = content + kBetween * gaps + (d->checkShown && !d->tips.empty() ? kBeforeBox - kBetween : 0.0f) + kBetween;
    float x = rect[0] + (rect[2] - (total - kBetween)) * 0.5f;
    const float y = rect[1] + rect[3] + 22.0f + (hasHint ? kHintLine : 0.0f);
    int index = 0;
    for (const DialogTip& tip : d->tips) {
        char name[24];
        sprintf_s(name, "findTip%d", index++);
        greeneye::hints::Draw(x, y, tip.label.c_str(), tip.binding, name, kIcon);
        x += kCap + kLetter * letters(tip.label) + kBetween;
    }
    if (!d->checkShown)
        return;
    if (!d->tips.empty())
        x += kBeforeBox - kBetween;
    const float boxY = y + kCheckBoxDy;
    DrawImageAt(x, boxY, kBox, kBox, d->checkOn ? kAssetBoxTicked : kAssetBoxEmpty, 0xffffffffu, 1.0f, "findCheck");
    d->checkRect[0] = x - 4.0f;
    d->checkRect[1] = boxY - 6.0f;
    d->checkRect[2] = checkWidth + 8.0f;
    d->checkRect[3] = kBox + 12.0f;
    if (checkKey)
        greeneye::hints::Draw(x + kBox + kBoxGap, y, d->checkLabel.c_str(), d->checkBinding, "findCheckTip", kIcon);
    else
        DrawLabelAt(x + kBox + kBoxGap, boxY + kCheckLabelDy, d->checkLabel.c_str(), "findCheckTip");
}

void DrawHint(Dialog* d)
{
#ifdef FIND_DEV
    {
        static ULONGLONG at;
        if (GetTickCount64() - at > 1000) {
            at = GetTickCount64();
            float cx = 0, cy = 0;
            bool cursor = ui::CursorInUi(cx, cy);
            DevLog("dialog rects: field %.1f %.1f %.1f %.1f, row %.1f %.1f %.1f %.1f, cursor %d %.1f %.1f", g_fieldRect[0], g_fieldRect[1],
                g_fieldRect[2], g_fieldRect[3], g_rowRect[0], g_rowRect[1], g_rowRect[2], g_rowRect[3], cursor, cx, cy);
        }
    }
#endif
    if ((!d->tips.empty() || d->checkShown) && greeneye::hints::CanDraw())
        DrawTips(d);
    else if (d->hint.len)
        DrawHintLabel(d->hint);
}

void DrawHintLabel(const Text& text)
{
    uint8_t* assets = Assets();
    if (!assets || !g_beginLabel)
        return;
    __try {
        alignas(16) uint8_t label[0x400] = {};
        g_beginLabel(label, &text, assets + kAssetSmallText, 0);
        label[0x3d] = 1;
        uint8_t* widget = *reinterpret_cast<uint8_t**>(label + 8);
        if (widget)
            *reinterpret_cast<uint16_t*>(widget + 0x6c) = 0x202;
        *reinterpret_cast<uint32_t*>(label + 0xb0) = kHintColour;
        *reinterpret_cast<float*>(label + 0xb4) = kHintAlpha;
        g_endLabel(label);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_beginLabel = nullptr;
        Log("dialog: could not draw the hint line; left out from now on");
    }
}

} // namespace

namespace {

void InitButton(uint8_t* b, const Text& label)
{
    memset(b, 0, 0x100);
    *reinterpret_cast<uint32_t*>(b + 0x04) = 0x10202;
    *reinterpret_cast<uint16_t*>(b + 0x08) = 0x100;
    *reinterpret_cast<uint32_t*>(b + 0x10) = 3;
    *reinterpret_cast<float*>(b + 0x4c) = 10.0f;
    *reinterpret_cast<float*>(b + 0x50) = 5.0f;
    *reinterpret_cast<float*>(b + 0x54) = 1.0f;
    b[0x58] = 1;
    memcpy(b + 0x78, &label, sizeof(label));
}

bool AddButton(uint8_t* desc, uint8_t* button)
{
    auto** data = *reinterpret_cast<uint8_t***>(desc + 0x20);
    uint64_t& count = *reinterpret_cast<uint64_t*>(desc + 0x28);
    uint64_t cap = *reinterpret_cast<uint64_t*>(desc + 0x30);
    if (!data || count >= cap)
        return false;
    data[count++] = button;
    return true;
}

} // namespace

Dialog* NewDialog(const char* title, const char* confirm)
{
    auto* d = new Dialog{};
    d->title = MakeText(title);
    d->confirmLabel = MakeText(confirm);
    g_dialogInit(d->desc);
    memcpy(d->desc + 0xa0, &d->title, sizeof(Text));
    *reinterpret_cast<float*>(d->desc + 0x164) = 800.0f;
    d->text = {d->buffer, 0, sizeof(d->buffer), nullptr, nullptr};
    *reinterpret_cast<TextSlice**>(d->desc + 0x18) = &d->text;
    InitButton(d->confirm, d->confirmLabel);
    InitButton(d->cancel, Loca(kLocaCancel));
    if (!AddButton(d->desc, d->confirm) || !AddButton(d->desc, d->cancel))
        Log("dialog: no room for the buttons");
    return d;
}

int DrawDialog(Dialog* d)
{
    g_drawing = d;
    g_barsDrawn = false;
    int r = g_dialog(d->desc);
    g_drawing = nullptr;
    if (r == 0 && d->confirm[7])
        r = 2;
    if (r == 0 && d->cancel[7])
        r = 1;
    return r;
}

namespace {
// Ends the field's edit (+0x1988 editing, +0x1989 on-screen keyboard) as the field itself
// would; the caret goes away. Returns the UI owner when the field is Find's, else null.
uint8_t* EndFieldEdit()
{
    auto root = static_cast<uint8_t*>(G());
    auto owner = root ? *reinterpret_cast<uint8_t**>(root + 0xd0) : nullptr;
    if (!g_findEditState || !owner || owner != g_findEditOwner || !*reinterpret_cast<void**>(owner))
        return nullptr;
    if (g_findEditState[0x1988]) {
        if (g_findEditState[0x1989] && g_closeKeyboard) {
            g_closeKeyboard(*reinterpret_cast<void**>(g_findEditState),
                *reinterpret_cast<uint32_t*>(g_findEditState + 8));
            g_findEditState[0x1989] = 0;
        }
        g_findEditState[0x1988] = 0;
    }
    return owner;
}
}

// Puts Find's field back into editing (the caret and typing come back): Enter ends the edit, and a search that found
// nothing keeps the dialog open, so the field has to take the keyboard again.
bool ResumeDialogField()
{
    __try {
        auto root = static_cast<uint8_t*>(G());
        auto owner = root ? *reinterpret_cast<uint8_t**>(root + 0xd0) : nullptr;
        if (!g_findEditState || !owner || owner != g_findEditOwner || !*reinterpret_cast<void**>(owner))
            return false;
        g_findEditState[0x1988] = 1;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void DisableDialogField()
{
    __try { EndFieldEdit(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// Native text editor publishes edit-active to UI owner +kTextEditActive (0x2fe70 before the 2026-12-01 patch).
// Stopping dialog draws alone leaves that flag set after an external close.
constexpr size_t kTextEditActive = 0x303c8;
void ReleaseDialogInput()
{
    __try {
        if (auto owner = EndFieldEdit(); owner && owner[kTextEditActive]) {
            Log("dialog: releasing Find text input (shared flag %u)", owner[kTextEditActive]);
            owner[kTextEditActive] = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("dialog: text input cleanup unavailable"); }
    g_findEditState = nullptr;
    g_findEditOwner = nullptr;
    g_pending.set = false;
}

// The shared edit-active flag as it is now (-1: unreadable); diagnostics only.
int TextInputFlag()
{
    __try {
        auto root = static_cast<uint8_t*>(G());
        auto owner = root ? *reinterpret_cast<uint8_t**>(root + 0xd0) : nullptr;
        return owner && *reinterpret_cast<void**>(owner) ? owner[kTextEditActive] : -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// Explicit bridge recovery for an already abandoned field in the backpack.
void RecoverDialogInput()
{
    __try {
        auto root = static_cast<uint8_t*>(G());
        auto owner = root ? *reinterpret_cast<uint8_t**>(root + 0xd0) : nullptr;
        if (owner && *reinterpret_cast<void**>(owner)) {
            Log("dialog: explicit recovery, shared text input flag %u", owner[kTextEditActive]);
            owner[kTextEditActive] = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("dialog: recovery unavailable"); }
}

const char* DialogText(Dialog* d, size_t* len)
{
    *len = d->text.len < sizeof(d->buffer) ? d->text.len : sizeof(d->buffer) - 1;
    return d->text.ptr;
}

void SetDialogText(Dialog* d, const std::string& text)
{
    size_t n = text.size() < sizeof(d->buffer) - 1 ? text.size() : sizeof(d->buffer) - 1;
    memcpy(d->buffer, text.data(), n);
    d->buffer[n] = 0;
    d->text.ptr = d->buffer;
    d->text.len = n;
    g_pending.text.assign(d->buffer, n);
    g_pending.set = true; // into the field's own edit state on the next draw
}

void SetDialogLines(Dialog* d, const std::vector<std::string>& lines)
{
    size_t n = lines.size() < 8 ? lines.size() : 8;
    for (size_t i = 0; i < n; ++i) {
        d->lineStore[i] = lines[i];
        d->lines[i] = MakeText(d->lineStore[i].c_str());
    }
    // The dialog's own list holds 4 inline; it is pointed at these 8 instead, and never needs
    // to grow (count <= capacity).
    *reinterpret_cast<Text**>(d->desc + 0xd0) = d->lines;
    *reinterpret_cast<uint64_t*>(d->desc + 0xd8) = n;
    *reinterpret_cast<uint64_t*>(d->desc + 0xe0) = 8;
}

void SetDialogTints(Dialog* d, const std::vector<uint32_t>& tints)
{
    for (size_t i = 0; i < 8; ++i)
        d->tints[i] = i < tints.size() ? tints[i] : 0;
}

uint32_t RarityColour(int rarity)
{
    // FbUiGlobalColors (assets + 0xd5ec) starts with FbUiRarityColors: undefined, common,
    // uncommon, rare, epic, legendary (UiColor, 8 bytes each; the first 4 the colour).
    uint8_t* assets = Assets();
    if (!assets || rarity < 0 || rarity > 4)
        return 0;
    uint32_t colour = 0;
    hot::Read(assets + 0xdba8 /* 0xd5ec before 2026-12-01 */ + 8 * (1 + rarity), &colour, sizeof(colour));
    return colour;
}

void SetDialogHighlights(Dialog* d, int selectedLine, int hoverLine, int shownLines)
{
    d->selectedLine = selectedLine;
    d->hoverLine = hoverLine;
    d->shownLines = shownLines;
}

void SetDialogScroll(Dialog* d, int first, int visible, int total)
{
    d->scrollFirst = first;
    d->scrollVisible = visible;
    d->scrollTotal = total;
}

namespace {
void NoteLine(Dialog* d, const uint8_t* label, const Text* text)
{
    const uint64_t shown = *reinterpret_cast<const uint64_t*>(d->desc + 0xd8);
    for (int i = 0; i < list_rows::kMax && i < static_cast<int>(shown); ++i)
        if (text->utf8 == d->lines[i].utf8) {
            float rect[4] = {};
            CopyRect(label, rect);
            g_lineRects[i] = {rect[0], rect[1], rect[2], rect[3]};
            g_lineCount = i + 1; // they come in order: the last one leaves the count
            return;
        }
}

// The row of one shown line: where the game put it, else (not known) the list split evenly.
bool DialogRow(const float area[4], int shown, int line, float out[4])
{
    list_rows::Rect rows[list_rows::kMax];
    if (line >= 0 && line < shown && g_lineCount == shown && list_rows::Rows(g_lineRects, shown, area[0], area[2], rows)) {
        memcpy(out, &rows[line], sizeof(rows[line]));
        return true;
    }
    return LineRow(area, shown, line, out);
}

// Bars behind the selected line (gold) and the line under the mouse (faint), over the width
// of the lines (the area between field and buttons, split evenly between the shown lines).
// Nine-slice boxes take their transparency from the colour's alpha byte (0xAABBGGRR); the float
// after it brightens (the menu's own highlight: 0xa6000000, 1.0).
uint64_t BoxColour(uint32_t rgb, float alpha)
{
    uint32_t a = static_cast<uint32_t>((std::min)(1.0f, (std::max)(0.0f, alpha)) * 255.0f + 0.5f);
    return Colour((a << 24) | (rgb & 0xffffffu), 1.0f);
}

void DrawLineBar(void* widget, const float area[4], int shown, int line, uint32_t colour, float alpha)
{
    uint8_t* assets = Assets();
    float row[4];
    if (line < 0 || line >= shown || !assets || !DialogRow(area, shown, line, row))
        return;
    // A little wider than the row: a line is as long as the row before it wraps, and stuck out of a narrower bar.
    float bar[4] = {row[0] - 4.0f, row[1] + 2.0f, row[2] + 8.0f, row[3] - 4.0f};
    float b = (std::min)(bar[3] / 2, 12.0f);
    float borders[4] = {b, b, b, b};
    g_nineSlice(widget, bar, assets + kAssetRoundedBox, borders, BoxColour(colour, alpha));
}

void DrawHighlights(Dialog* d, void* widget)
{
    float area[4];
    if (!g_nineSlice || d->shownLines <= 0 || !DialogListArea(d, area))
        return;
    __try {
        for (int i = 0; i < d->shownLines && i < 8; ++i)
            if (d->tints[i])
                DrawLineBar(widget, area, d->shownLines, i, d->tints[i] & 0xffffffu, (d->tints[i] >> 24) / 255.0f);
        if (d->hoverLine != d->selectedLine)
            DrawLineBar(widget, area, d->shownLines, d->hoverLine, 0xffffffu, 0.10f);
        DrawLineBar(widget, area, d->shownLines, d->selectedLine, 0x3cc8ffu, 0.22f);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        d->shownLines = 0;
    }
}

// A scroll bar right of the list when it holds more than it shows: a dim track and a gold thumb
// (FbUiPrimitives roundedBoxSmall), drawn with the button row's widget (images take absolute
// rects and are not clipped to their widget).
void DrawScroll(Dialog* d, void* widget)
{
    uint8_t* assets = Assets();
    list_rows::Bar bar;
    if (!assets || !g_nineSlice || !DialogScrollBar(d, bar))
        return;
    const float wider = d->scrollHot ? 3.0f : 0.0f; // it can be taken: a little wider and brighter under the mouse
    const float b = bar.track.w / 2 + wider;
    float track[4] = {bar.track.x - wider, bar.track.y, bar.track.w + 2 * wider, bar.track.h};
    float thumb[4] = {bar.thumb.x - wider, bar.thumb.y, bar.thumb.w + 2 * wider, bar.thumb.h};
    float borders[4] = {b, b, b, b};
    __try {
        g_nineSlice(widget, track, assets + kAssetRoundedBox, borders, BoxColour(0xffffffu, d->scrollHot ? 0.25f : 0.15f));
        g_nineSlice(widget, thumb, assets + kAssetRoundedBox, borders, BoxColour(0x3cc8ffu, d->scrollHot ? 1.0f : 0.85f));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        d->scrollTotal = 0;
    }
}
} // namespace

// The row of one shown line inside the list area. The game leaves more room above the first
// line and below the last than between lines; measured against the field's height (which scales
// with the UI the same way): pitch 0.73, above 0.475, below 0.25 of it. When those do not fit
// the area (another layout), the area is split evenly.
bool LineRow(const float area[4], int shown, int line, float out[4])
{
    if (shown <= 0 || line < 0 || line >= shown)
        return false;
    float fh = g_fieldRect[3];
    float above = 0.475f * fh, below = 0.25f * fh;
    float pitch = (area[3] - above - below) / shown;
    if (!(fh > 0.0f) || pitch < 0.4f * fh || pitch > 1.2f * fh) {
        above = 0.0f;
        pitch = area[3] / shown;
    }
    out[0] = area[0];
    out[1] = area[1] + above + pitch * line;
    out[2] = area[2];
    out[3] = pitch;
    return true;
}

// The Worst Map Mod finds this one by its compiled bytes (up to 1.5.0 at least): leave it, LineRow and DialogListArea as they
// are and out of line. Its own rows are always one line high. Find asks DialogRowAt.
__declspec(noinline) int DialogLineAt(Dialog* d, int shown, float x, float y)
{
    float area[4], row[4];
    if (!DialogListArea(d, area) || x < area[0] || x >= area[0] + area[2])
        return -1;
    for (int i = 0; i < shown; ++i)
        if (LineRow(area, shown, i, row) && y >= row[1] && y < row[1] + row[3])
            return i;
    return -1;
}

int DialogRowAt(Dialog* d, int shown, float x, float y)
{
    float area[4], row[4];
    if (g_lineCount != shown || !DialogListArea(d, area))
        return DialogLineAt(d, shown, x, y);
    if (x < area[0] || x >= area[0] + area[2])
        return -1;
    for (int i = 0; i < shown; ++i)
        if (DialogRow(area, shown, i, row) && y >= row[1] && y < row[1] + row[3])
            return i;
    return -1;
}

bool DialogScrollBar(Dialog* d, list_rows::Bar& out)
{
    float area[4];
    return DialogListArea(d, area) && list_rows::BarOf(area, d->scrollFirst, d->scrollVisible, d->scrollTotal, out);
}

void SetDialogScrollHot(Dialog* d, bool hot)
{
    d->scrollHot = hot;
}

bool DialogListArea(Dialog*, float out[4])
{
    float top = g_fieldRect[1] + g_fieldRect[3], bottom = g_rowRect[1];
    if (!(g_fieldRect[2] > 0 && g_rowRect[2] > 0 && bottom > top + 10.0f))
        return false;
    float left = g_rowRect[0], right = g_rowRect[0] + g_rowRect[2];
    out[0] = left;
    out[1] = top;
    out[2] = right - left;
    out[3] = bottom - top;
    return true;
}

bool CursorInUi(float& x, float& y)
{
    HWND foreground = GetForegroundWindow();
    DWORD pid = 0;
    if (foreground)
        GetWindowThreadProcessId(foreground, &pid);
    if (pid != GetCurrentProcessId())
        return false;
    POINT cursor{};
    RECT client{};
    if (!GetCursorPos(&cursor) || !ScreenToClient(foreground, &cursor) || !GetClientRect(foreground, &client) ||
        client.right <= 0 || client.bottom <= 0)
        return false;
    // The UI is at least 1920 x 1080 units, the other side as the window's aspect makes it: 3840 x 1080 at
    // 5120 x 1440 pixels (Auto Loot measured the root), 1920 x 1200 at 2560 x 1600 (the dialog's rows, 2026-11-14;
    // 1080 high there put the cursor 10% off and clicks missed the lines). No widget is begun here: this runs after
    // the game's UI frame, where a widget without a parent faults.
    float scale = (std::max)(1920.0f / static_cast<float>(client.right), 1080.0f / static_cast<float>(client.bottom));
    x = cursor.x * scale;
    y = cursor.y * scale;
    return true;
}

void SetDialogTips(Dialog* d, const std::vector<DialogTip>& tips)
{
    d->tips = tips;
}

void SetDialogHint(Dialog* d, const std::string& hint)
{
    if (d->hintStore == hint)
        return;
    d->hintStore = hint;
    d->hint = MakeText(d->hintStore.c_str());
}

void SetDialogCheckbox(Dialog* d, bool shown, bool on, const std::string& label, const greeneye::input::Binding& binding)
{
    d->checkShown = shown;
    d->checkOn = on;
    d->checkLabel = label;
    d->checkBinding = binding;
    if (!shown)
        memset(d->checkRect, 0, sizeof(d->checkRect));
}

bool DialogCheckboxAt(Dialog* d, float x, float y)
{
    const float* r = d->checkRect;
    return d->checkShown && r[2] > 0 && x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3];
}

void ClearDialog(Dialog* d)
{
    SetDialogLines(d, {});
    d->text.len = 0;
    g_pending = {};
    g_drawing = nullptr;
    d->confirm[7] = 0;
    d->cancel[7] = 0;
}

} // namespace ui

namespace ui {
bool DrawMesh(const smooth_highlight::Batch& batch) {
    if(!G()||!g_begin||!g_end||!ui_mesh::Ready())return false;
    Widget widget;g_begin(widget.raw,0);
    bool result=ui_mesh::Draw(widget.raw,batch);g_end(widget.raw);return result;
}
}

namespace ui {
// FbUiBundle icons.genericIcons.star5: the five-point star that marks found chests (reflected types, build 2026-11-04;
// chosen 2026-11-17 from the game's icons; the map mod pins Find's chests with the same one).

bool DrawPass()
{
    __try {
        auto* g = g_uiCtx ? static_cast<uint8_t*>(g_uiCtx()) : nullptr;
        const uint8_t* ctx = g ? *reinterpret_cast<uint8_t* const*>(g + 0x18) : nullptr;
        return !ctx || *reinterpret_cast<const uint32_t*>(ctx + 8) == 4u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}

void* g_iconFault;
bool DrawStorageIcons(const IconSpot* spots, int count, float size, uint32_t rgba)
{
    uint8_t* assets = Assets();
    auto& n = greeneye::hints::Game();
    if (count <= 0 || !assets || !n.beginLayer || !n.endLayer || !n.named || !n.end || !g_begin || !g_end || !g_drawImage)
        return false;
    __try {
        alignas(16) uint8_t layer[0x400]{};
        const auto layerName = greeneye::hints::MakeText("findCompass");
        n.beginLayer(layer, &layerName, 1, 0x17, -1, 0);
        alignas(16) uint8_t root[0x80]{};
        n.named(root, &layerName);
        alignas(16) uint8_t tmp[16];
        // The layer and its widgets are made in every UI pass (made in the drawing pass alone, nothing showed:
        // 2026-11-25); the images only in the pass that draws.
        const bool draw = DrawPass();
        const uint32_t* image = draw ? g_image(g_uiCtx(), tmp, assets + kAssetStorageIcon) : nullptr;
        for (int i = 0; i < count; ++i) {
            Widget icon;
            g_begin(icon.raw, 0);
            if (uint8_t* node = icon.Handle()) {
                *reinterpret_cast<uint16_t*>(node + 0x6e) = 0x0101;
                *reinterpret_cast<uint64_t*>(node + 0x70) = Pack(spots[i].cx - size / 2, spots[i].cy - size / 2);
                g_setSize(node, Pack(size, size));
                float rect[4];
                memcpy(rect, node + 0x114, sizeof(rect));
                uint64_t c = Colour(rgba, spots[i].alpha);
                if (draw) g_drawImage(icon.raw, rect, image, &c);
            }
            g_end(icon.raw);
        }
        n.end(root);
        n.endLayer(layer);
        return true;
    } __except (g_iconFault = GetExceptionInformation()->ExceptionRecord->ExceptionAddress, EXCEPTION_EXECUTE_HANDLER) {
        static bool logged;
        if (!logged) { logged = true; Log("compass: fault drawing the stars at %p (game at %p)", g_iconFault, static_cast<void*>(GetModuleHandleW(nullptr))); }
        return false;
    }
}

bool DrawStorageIcon(float cx, float cy, float size, uint32_t rgba, float alpha)
{
    return DrawImageAt(cx - size / 2, cy - size / 2, size, size, kAssetStorageIcon, rgba, alpha, "findCompass");
}

bool DrawAssetIcon(size_t asset, float cx, float cy, float size, uint32_t rgba, float alpha)
{
    return DrawImageAt(cx - size / 2, cy - size / 2, size, size, asset, rgba, alpha, "findCompass");
}

static float LineWidth(const char* utf8) { return wrap::Width(std::string(utf8)); } // (a string has no place beside a __try)

bool DrawHudLine(const char* utf8, float screenWidth, float alpha)
{
    uint8_t* assets = Assets();
    auto& n = greeneye::hints::Game();
    if (!assets || !n.beginLayer || !n.endLayer || !n.named || !n.end || !g_begin || !g_end || !g_drawImage || !g_beginLabel || !g_endLabel)
        return false;
    constexpr float kTop = 90.0f, kHeight = 60.0f, kEdge = 3.0f, kTextTop = 16.0f; // as Undying Flameborn's line
    const float w = (std::min)(LineWidth(utf8) + 48.0f, screenWidth - 40.0f), x = (screenWidth - w) / 2;
    __try {
        alignas(16) uint8_t layer[0x400]{};
        const auto layerName = greeneye::hints::MakeText("findHudLine");
        n.beginLayer(layer, &layerName, 1, 0x17, -1, 0);
        alignas(16) uint8_t root[0x80]{};
        n.named(root, &layerName);
        {
            const uint32_t none[4]{};
            auto band = [&](float top, float height, uint32_t rgba) {
                Widget box;
                g_begin(box.raw, 0);
                if (uint8_t* node = box.Handle()) {
                    *reinterpret_cast<uint16_t*>(node + 0x6e) = 0x0101;
                    *reinterpret_cast<uint64_t*>(node + 0x70) = Pack(x, top);
                    g_setSize(node, Pack(w, height));
                    float rect[4];
                    memcpy(rect, node + 0x114, sizeof(rect));
                    const uint64_t c = Colour(rgba, alpha);
                    if (DrawPass()) {
                        g_drawImage(box.raw, rect, none, &c);
                        if (static int logged = 0; logged < 6 && ++logged) DevLog("hud line: band at %.0f %.0f %.0f %.0f", rect[0], rect[1], rect[2], rect[3]);
                    }
                }
                g_end(box.raw);
            };
            band(kTop, kHeight, 0xf0201711u);
            band(kTop, kEdge, 0xff68cce8u);
            Widget line;
            g_begin(line.raw, 0);
            if (uint8_t* node = line.Handle()) {
                *reinterpret_cast<uint16_t*>(node + 0x6e) = 0x0101;
                *reinterpret_cast<uint64_t*>(node + 0x70) = Pack(x, kTop + kTextTop);
                g_setSize(node, Pack(w, 30.0f));
            }
            const Text text = MakeText(utf8);
            alignas(16) uint8_t label[0x400] = {};
            g_beginLabel(label, &text, assets + kAssetSmallText, 0);
            if (uint8_t* node = *reinterpret_cast<uint8_t**>(label + 8)) {
                *reinterpret_cast<uint16_t*>(node + 0x6c) = 0x0202; // centred
                *reinterpret_cast<uint64_t*>(node + 0x90) = Pack(1, 0);
            }
            label[0x3d] = 1;
            *reinterpret_cast<uint32_t*>(label + 0xb0) = kCheckLabelColour;
            *reinterpret_cast<float*>(label + 0xb4) = alpha;
            g_endLabel(label);
            g_end(line.raw);
        }
        n.end(root);
        n.endLayer(layer);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        static bool logged;
        if (!logged) { logged = true; Log("hud line: fault drawing it"); }
        return false;
    }
}

bool DrawSmallLabel(float x, float y, const char* utf8)
{
    return DrawLabelAt(x, y, utf8, "findCompassLabel");
}
} // namespace ui

#pragma once
// The search list's rows, scroll bar and steps. No game code in here (tools/list-rows-tests.cpp).
#include <algorithm>

namespace list_rows {

constexpr int kMax = 8; // the dialog shows up to 8 lines
struct Rect { float x, y, w, h; };

// The rows behind the shown lines, from where the game laid the lines out: a long one wraps onto a second line and its row
// is taller (FrostdevFelup, 2026-12-26: evenly split rows slipped out of step there). Each row reaches halfway to its
// neighbors, the first and last as far out. False when the places don't make sense (not laid out yet).
inline bool Rows(const Rect* lines, int n, float left, float width, Rect* out)
{
    if (n <= 0 || n > kMax)
        return false;
    constexpr float kAlone = 6.0f; // the room around a line without neighbors
    for (int i = 0; i < n; ++i)
        if (!(lines[i].w > 0.0f && lines[i].h > 4.0f && lines[i].h < 400.0f) || (i && lines[i].y < lines[i - 1].y + lines[i - 1].h - 1.0f))
            return false;
    auto between = [&](int i) { return (std::max)(0.0f, lines[i + 1].y - lines[i].y - lines[i].h) / 2; }; // half the gap under line i
    for (int i = 0; i < n; ++i) {
        const float above = i ? between(i - 1) : n > 1 ? between(0) : kAlone;
        const float below = i + 1 < n ? between(i) : n > 1 ? between(n - 2) : kAlone;
        out[i] = {left, lines[i].y - above, width, lines[i].h + above + below};
    }
    return true;
}

struct Bar { Rect track, thumb; };

// The scroll bar right of the list {x, y, w, h}. False when everything shows or there is no room.
inline bool BarOf(const float area[4], int first, int visible, int total, Bar& out)
{
    if (visible <= 0 || total <= visible || area[3] - 12.0f < 20.0f)
        return false;
    constexpr float w = 6.0f;
    out.track = {area[0] + area[2] + 14.0f, area[1] + 6.0f, w, area[3] - 12.0f};
    out.thumb = out.track;
    out.thumb.h = (std::max)(out.track.h * visible / total, 2 * w);
    out.thumb.y += (out.track.h - out.thumb.h) * std::clamp(first, 0, total - visible) / (total - visible);
    return true;
}

// Whether the point is on the bar, with some room around it: it is only a few units wide.
inline bool OnBar(const Bar& bar, float x, float y)
{
    return x >= bar.track.x - 8.0f && x < bar.track.x + bar.track.w + 14.0f && y >= bar.track.y - 6.0f && y < bar.track.y + bar.track.h + 6.0f;
}

// The first line shown with the thumb's top dragged to thumbY.
inline int FirstAt(const Bar& bar, float thumbY, int visible, int total)
{
    const float room = bar.track.h - bar.thumb.h;
    if (total <= visible || room <= 0.0f)
        return 0;
    return static_cast<int>(std::clamp((thumbY - bar.track.y) / room, 0.0f, 1.0f) * (total - visible) + 0.5f);
}

// Holding the bar. The bar stays as it was when taken: a wrapped line coming into view makes the list taller, and following
// that would make it jump between two places under a mouse that doesn't move.
struct Drag {
    bool held = false;
    Bar bar{};
    float grab = 0.0f; // the mouse from the thumb's top

    void Take(const Bar& now, float y)
    {
        held = true;
        bar = now;
        const bool onThumb = y >= now.thumb.y && y < now.thumb.y + now.thumb.h;
        grab = onThumb ? y - now.thumb.y : now.thumb.h / 2; // beside the thumb: it comes to the mouse
    }
    int First(float y, int visible, int total) const { return FirstAt(bar, y - grab, visible, total); }
};

// The line Up and Down go to: on from the chosen one while it shows, else (scrolled away from it) the top or bottom line shown.
inline int Step(int selected, int first, int visible, int total, int step)
{
    if (total <= 0)
        return -1;
    if (selected >= first && selected < first + visible && selected < total)
        return ((selected + step) % total + total) % total;
    if (selected < 0 && first == 0)
        return step > 0 ? 0 : total - 1;
    return step > 0 ? first : (std::min)(first + visible, total) - 1;
}

} // namespace list_rows

// Offline tests of src/list_rows.h: the search list's rows, scroll bar and steps (FrostdevFelup's reports, 2026-12-26).
#include <cmath>
#include <cstdio>
#include "../src/list_rows.h"
using namespace list_rows;

static int failed = 0;
static void Check(const char* what, bool ok) { printf("%-86s %s\n", what, ok ? "OK" : "FAILED"); failed += !ok; }

// Seven lines of 30 units, 15 apart, with the ones in mask wrapped onto a second line.
static int Lines(Rect* out, unsigned mask, float top = 400.0f)
{
    float y = top;
    for (int i = 0; i < 7; ++i) {
        out[i] = {560.0f, y, 800.0f, mask >> i & 1 ? 60.0f : 30.0f};
        y += out[i].h + 15.0f;
    }
    return 7;
}

int main()
{
    Rect lines[kMax], rows[kMax];
    bool inside = true, touching = true, even = true;
    int evenWrong = 0;
    for (unsigned mask = 0; mask < 128; ++mask) {
        const int n = Lines(lines, mask);
        if (!Rows(lines, n, 500.0f, 900.0f, rows)) { inside = false; continue; }
        for (int i = 0; i < n; ++i) {
            const float middle = lines[i].y + lines[i].h / 2;
            inside &= rows[i].y < lines[i].y && rows[i].y + rows[i].h > lines[i].y + lines[i].h && rows[i].x == 500.0f && rows[i].w == 900.0f;
            touching &= !i || std::fabs(rows[i - 1].y + rows[i - 1].h - rows[i].y) < 0.01f;
            if (!mask) even &= std::fabs(rows[i].h - 45.0f) < 0.01f;
            // the old way: the whole height divided by the number of lines
            const float top = rows[0].y, pitch = (rows[n - 1].y + rows[n - 1].h - top) / n;
            evenWrong += mask && !(middle >= top + pitch * i && middle < top + pitch * (i + 1));
        }
    }
    printf("evenly split rows miss their line's middle %d times over the 127 lists with wrapped lines\n", evenWrong);
    Check("every row holds its whole line, wrapped or not", inside);
    Check("rows touch: no gap where the mouse is on none", touching);
    Check("one-line rows are all the same height", even);
    Check("the evenly split rows (up to 1.2.27) do slip", evenWrong > 0);

    Lines(lines, 0);
    Check("one line alone has a row", Rows(lines, 1, 500.0f, 900.0f, rows) && rows[0].y < 400.0f && rows[0].h > 30.0f);
    lines[3].h = 0;
    Check("a line that isn't laid out yet: no rows", !Rows(lines, 7, 500.0f, 900.0f, rows));
    Lines(lines, 0);
    lines[4].y = lines[2].y;
    Check("lines out of order: no rows", !Rows(lines, 7, 500.0f, 900.0f, rows));
    Check("none or too many: no rows", !Rows(lines, 0, 0, 1, rows) && !Rows(lines, 9, 0, 1, rows));

    const float area[4] = {500.0f, 380.0f, 900.0f, 330.0f};
    Bar bar;
    Check("no bar when everything shows", !BarOf(area, 0, 7, 7, bar));
    bool back = true, within = true;
    for (int total : {8, 9, 20, 60, 512})
        for (int first = 0; first <= total - 7; ++first) {
            const bool have = BarOf(area, first, 7, total, bar);
            within &= have && bar.thumb.y >= bar.track.y - 0.01f && bar.thumb.y + bar.thumb.h <= bar.track.y + bar.track.h + 0.01f;
            back &= FirstAt(bar, bar.thumb.y, 7, total) == first; // taken and not moved: the list stays where it is
        }
    Check("the thumb stays on the track", within);
    Check("taking the thumb without moving it leaves the list alone", back);

    BarOf(area, 10, 7, 60, bar);
    Drag drag;
    drag.Take(bar, bar.thumb.y + 5.0f);
    Check("taken off center: the list doesn't move", drag.First(bar.thumb.y + 5.0f, 7, 60) == 10);
    Check("dragged past the ends: the first and the last lines", drag.First(-1000.0f, 7, 60) == 0 && drag.First(5000.0f, 7, 60) == 53);
    int last = 0;
    bool rising = true;
    for (float y = 300.0f; y < 800.0f; y += 1.0f) { const int at = drag.First(y, 7, 60); rising &= at >= last; last = at; }
    Check("dragging down only ever goes down the list", rising && last == 53);
    drag.Take(bar, bar.track.y + bar.track.h - 1.0f);
    Check("a press beside the thumb brings it there", drag.First(bar.track.y + bar.track.h - 1.0f, 7, 60) == 53);
    // A wrapped line coming into view makes the list 30 units taller: the same mouse must still mean the same line.
    drag.Take(bar, bar.thumb.y + 5.0f);
    const int before = drag.First(500.0f, 7, 60);
    const float taller[4] = {500.0f, 365.0f, 900.0f, 360.0f};
    BarOf(taller, before, 7, 60, bar);
    Check("the list growing under a still mouse doesn't move it", drag.First(500.0f, 7, 60) == before);
    Check("on the bar, beside it, and not on the lines", OnBar(bar, bar.track.x + 3, 400.0f) && OnBar(bar, bar.track.x - 6, 400.0f) &&
                                                             !OnBar(bar, 500.0f + 899.0f, 400.0f) && !OnBar(bar, bar.track.x + 60, 400.0f));

    Check("Down with nothing chosen: the first line", Step(-1, 0, 7, 20, 1) == 0);
    Check("Up with nothing chosen: the last line of all", Step(-1, 0, 7, 20, -1) == 19);
    Check("Down after scrolling: the top line shown", Step(-1, 5, 7, 20, 1) == 5);
    Check("Up after scrolling: the bottom line shown", Step(-1, 5, 7, 20, -1) == 11);
    Check("a chosen line that shows: the next one", Step(6, 5, 7, 20, 1) == 7 && Step(6, 5, 7, 20, -1) == 5);
    Check("a chosen line scrolled away: from what shows", Step(2, 10, 7, 20, 1) == 10 && Step(19, 0, 7, 20, 1) == 0);
    Check("round the ends", Step(19, 13, 7, 20, 1) == 0 && Step(0, 0, 7, 20, -1) == 19);
    Check("a short list, and none", Step(2, 0, 7, 3, 1) == 0 && Step(-1, 0, 7, 0, 1) == -1);

    printf(failed ? "%d FAILED\n" : "all OK\n", failed);
    return failed != 0;
}

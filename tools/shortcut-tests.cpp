// Offline tests of src/shortcut.h: what the search's shortcut does where you are. build/run: tools\shortcut-tests.bat
#include <cstdio>
#include "../src/shortcut.h"

using namespace shortcut;

static int g_failed = 0;
static void Check(const char* what, bool ok)
{
    printf("%-76s %s\n", what, ok ? "OK" : "FAIL");
    g_failed += !ok;
}

int main()
{
    const Place base{Screen::Playing, true, false}, field{Screen::Playing, false, false};
    const Place baseFight{Screen::Playing, true, true}, fieldFight{Screen::Playing, false, true};
    Check("in a base the search opens", Opens(base) && AnswerTo(base, true, false) == Answer::Open && AnswerTo(base, false, false) == Answer::Open);
    Check("away from a base the buttons are the game's, and a line says why", !Opens(field) && AnswerTo(field, true, false) == Answer::SayNotInBase &&
          AnswerTo(field, false, false) == Answer::SayNotInBase);
    Check("a fight away from a base: a controller gets nothing at all", !Opens(fieldFight) && AnswerTo(fieldFight, true, false) == Answer::Nothing);
    Check("a fight away from a base: the keyboard gets the line", AnswerTo(fieldFight, false, true) == Answer::SayNotInBase);
    Check("a fight in a base: the buttons are the game's", !Opens(baseFight));
    Check("a fight in a base: a controller gets the line once a fight", AnswerTo(baseFight, true, false) == Answer::SayFight &&
          AnswerTo(baseFight, true, true) == Answer::Nothing);
    Check("a fight in a base: the keyboard gets it every time", AnswerTo(baseFight, false, true) == Answer::SayFight);
    Check("the Skills page opens anywhere", Opens({Screen::Skills, false, true}));
    Check("the inventory opens in a base, a fight or not", Opens({Screen::Inventory, true, true}) && !Fighting({Screen::Inventory, true, true}));
    Check("the inventory away from a base says why", AnswerTo({Screen::Inventory, false, false}, true, false) == Answer::SayNotInBase);
    Check("any other screen: nothing", AnswerTo({Screen::Other, true, false}, false, false) == Answer::Nothing && !Opens({Screen::Other, true, false}));

    Fight f;
    Check("no enemy: no fight", !f.Update(false, 100000));
    Check("an enemy after you: at once", f.Update(true, 100010));
    f.told = true;
    Check("it drops out for a moment: still a fight, the line stays said", f.Update(false, 100500) && f.Update(true, 101000) && f.told);
    Check("3 s after the last sign it is still on", f.Update(false, 101000 + kFightOverMs) && f.told);
    Check("later it is over, and the next fight may say it again", !f.Update(false, 101001 + kFightOverMs) && !f.told);
    Check("the next enemy starts one", f.Update(true, 200000) && !f.told);
    printf(g_failed ? "%d FAILED\n" : "all passed\n", g_failed);
    return g_failed != 0;
}

FIND - BASE STORAGE SEARCH  -  Enshrouded mod, version 1.2.30
=============================================================

Press Shift+F in your base, type what you are looking for, and the chests that hold it
light up. Open one and the items you searched for glow gold inside it.


INSTALL
-------
1. Close Enshrouded.
2. In Steam: right-click Enshrouded > Manage > Browse local files.
   This opens the game folder (the one with enshrouded.exe), usually
   C:\Program Files (x86)\Steam\steamapps\common\Enshrouded
3. Copy everything from this zip into that folder, keeping the folders:
       dbgcore.dll                 next to enshrouded.exe
       greeneye\find\find.dll
       greeneye\find\mod.json
4. Start the game, stand inside one of your bases and press Shift+F.

Updating from Find 1.0.x: delete wsock32.dll from the game folder. Your find.ini moves to
greeneye\find\ by itself on the first start.

Vortex: "Mod Manager Download" works with Vortex's Enshrouded extension 0.4.1 or newer, which
puts the Greeneye Loader in place for you.

Linux (Steam Deck, Proton, Wine): after copying the files,
1. rename dbgcore.dll to dinput8.dll (Wine never loads the name dbgcore.dll), and
2. in Steam, right-click Enshrouded > Properties > Launch Options and enter
       WINEDLLOVERRIDES="dinput8=n,b" %command%
greeneye\linux\LINUX.txt has the full guide: Lutris, plain Wine, dedicated servers, and what
to do when another mod already uses dinput8.dll. This needs the Greeneye Loader 1.2.5 that
comes in this zip.


USE
---
- Type an item, a chest name, or a kind of item. Suggestions appear as you type, with how
  many there are and in how many chests:  Granite Block - 996 in 1 chest
- Tab / Shift+Tab (or Down / Up) go through the suggestions and Enter finds, or click one
  with the mouse to find it at once. The mouse wheel or the scroll bar moves through a long
  list without changing what you typed; Esc cancels.
- Things you placed (stations, beds, torches, chests) are found by name too. When your chests
  also hold some, the search lights those chests, and a line of its own, "placed here", lights
  the ones that stand in your base.
- Exact match (Ctrl+E, or Y on a controller), a checkbox in the search box: off, a search
  of several words also lists names with only some of the words, lower down ("ring mana"
  lists the Mana rings first, then other rings); on, only names that hold the whole text.
- Typed text finds every name with a word starting with it: "stone" finds Stone and Rough
  Stone Block, "arrow" finds every arrow but not Narrow Wall.
- The NPCs and crafting stations of your base that can make what you searched for light up
  too: "bandage" lights your Hunter. Items no chest holds but your base can make are
  suggested as "can be made here", or "made here, not unlocked yet" when you haven't
  unlocked the recipe yet.
- A suggestion picked with Tab or the mouse finds just that item, chest or kind.
- The matching chests pulse with the game's own highlight, and gold stars on the game's
  compass show which way they are. With The Worst Map Mod (1.3.54 or newer) they show on
  the World Map and the minimap too. A chest stops pulsing a few
  seconds after you reach it or open it. Every pulse ends after three minutes, with your
  next search, or when you leave the base.
- Open a matching chest and the found items in it glow gold for about five seconds, the
  first time you open it. The same in a crafting menu: open the lit Kitchen and the dish
  you searched for glows in its recipe list.

Find opens only while you play or have your backpack open, never while you type in chat,
rename something or write on a signpost. While an enemy is after you the shortcut stays the
game's, so LB+X on a controller blocks and attacks as usual.


THE SKILL TREE
--------------
On the Skills page, Shift+F (LB+X on a controller) searches the skill tree instead of your
chests. Type part of a skill's name or of what it does, in the game's language; categories
such as Guardian are listed too. The skills found pulse gold for 5 seconds, and a single
match brings the view to it. Esc closes only the search. It works however you open the Skills page (H, or the Skills
tab of any menu page), and on the Reskill page. Skills that other mods add to the game's
tree are found too.


WHAT YOU CAN SEARCH FOR
-----------------------
- Items, by the name the game shows.
- Kinds of items: categories (Consumables, Ammunition, Materials, ...), rarities (Uncommon
  to Legendary), item types (One-Handed Axe, ...) and perks (Backstab Damage, ...). They
  are labelled in the list:  Perk: Backstab Damage - 12 items in 3 chests
- Item levels: "level 55" finds items that are level 55 now or will be once fully upgraded
  (Cutthroat Boots at 10/15 count for both 10 and 15).
- Effects: what a food or potion gives, such as "oxygen" for the foods with Maximum Oxygen,
  or "stamina". Listed as:  Effect: Maximum Oxygen - 3 items in 2 chests
- Chest names you gave yourself with Rename. The game's own chest titles ("Storage Chest"
  and its variants) are not searched, as every unnamed chest would match.

Find searches the chests and crafting stations of the base you stand in. Outside a base it
stays closed and a short message says so.


SETTINGS
--------
greeneye\find\find.ini (written with the defaults on the first start; settings an older
find.ini lacks are added to it):
    hotkey = Shift+F     the key that opens the search. A letter, a digit or F1-F12,
                         optionally with Shift+, Ctrl+ and/or Alt+ in front.
                         Examples: Ctrl+F, Alt+G, F6.
    glow_seconds = 180   the found chests glow at most this long (10-3600), or until
                         your next search
    near_meters = 2.5    coming this close to a found chest counts as reaching it (0.5-20)
    near_seconds = 3     a chest stops glowing this long after you reach or open it (0-60)
    exact_match = 0      the Exact match checkbox, saved when you switch it in the search
                         box; exact_key = Ctrl+E, Pad:Y switches it
    through_walls = glow how lit chests, NPCs and stations show through walls: glow (a
                         glowing 3D copy), icon (a marker over each, lighter on the
                         graphics card) or silhouette (an outline on the HUD)
Restart the game after changing them.


LANGUAGES
---------
Find follows the language set in the game. Item, perk, category and rarity names are the
game's own. Find's few texts of its own are in English, German, French, Spanish, Italian,
Portuguese, Polish, Russian, Ukrainian, Japanese, Korean, Chinese and Turkish.


UNINSTALL
---------
Delete greeneye\find. If no other mod is left in the greeneye folder, delete dbgcore.dll
and the greeneye folder too.


GOOD TO KNOW
------------
- Client-side only. Servers need nothing installed, and other players do not need the mod.
- Only reads your chests: it never moves, adds or removes items.
- dbgcore.dll is the Greeneye Loader: it loads the mods in the greeneye folder (Find,
  Continue, Auto Loot and Quick Deposit share it) and forwards everything else to Windows'
  own dbgcore.dll.
- Works next to other mods. Where another mod (Creative Mode, Quick Deposit, Auto Loot)
  hooks the same game function, Find chains onto its hook instead of replacing it.
- Made for the current game version (build 1287369). When the game starts, Find looks up
  everything it uses in the game itself. If a game update changes something it needs, only
  the parts that depend on it switch off (find.log says which) and the rest keeps working;
  if the search itself can't work, Find switches itself off and writes "inactive" to
  find.log instead of risking a crash.
- If something goes wrong, greeneye\find\find.log says what the mod did and
  greeneye\loader.log what the loader did; please post both with a bug report.


CHANGES
-------
1.2.30
- The skill tree search finds skills that other mods add to the game's tree, such as the
  67 from Flameborn Skills. Before, with that many extra skills, it found almost nothing,
  not even the game's own skills (requested by Pickstar).

1.2.29
- On a controller, LB+X blocks and attacks in a fight instead of opening the search. Find
  stays closed until about 3 seconds after no enemy is after you anymore (reported by
  FrostdevFelup).
- Outside your bases the shortcut no longer opens an empty search box. A short message
  tells you to stand inside a base, and the game gets the keys and buttons.
- Pressing the shortcut during a fight in your base shows a short message too. From your
  backpack you can still search there, and the skill tree search still opens anywhere.

1.2.28
- The highlight and your clicks follow each row's real height, so results that wrap onto a
  second line are marked and picked correctly (reported by FrostdevFelup).
- The mouse wheel only scrolls the list, and you can drag the scroll bar. What you typed
  and picked stays as it is (suggested by FrostdevFelup).
- Searching for something you both store and have placed, such as a Small Magic Chest,
  lights only the chests holding it. The placed ones get their own line, "placed here"
  (reported by FrostdevFelup).
- The mouse wheel also scrolls the list when you open the search from your backpack.
- Fixed: a possible crash after opening the menus of several Greeneye mods.
- Kiln: the Duration slider ends at 600 seconds, so a short time is easier to set. You can
  still type a higher number, up to 3600.
- Kiln: a setting you change in the launcher now reaches the game (thanks to a report by
  JoteRuso), and Find no longer adds a button to the pause menu (thanks to a report by
  Pickstar).
- Kiln no longer lists Shift+F as a clash between Find and The Worst Map Mod.

1.2.27
- Fixed: in some sessions Find searched only the first 8 slots of each chest and skipped
  many ordinary chests, so items you had weren't found. It depended on where your base is
  on the map (reported by Indiscriminate).
- Ordinary storage chests count as chests again. Since the December 1 game update Find had
  treated them as crafting stations.

1.2.26
- Kiln no longer warns about a clash when this mod and another Greeneye mod change the same game function: the Greeneye loader runs both. Needs Kiln 0.2.0-dev.33.15 or newer.

1.2.25
- With The Worst Map Mod's minimap showing, Find's Icon and Silhouette marks now draw under the minimap instead of over it.
- Optional Kiln settings are grouped into sections, with a picture for Enabled and for Through walls.

1.2.24
- Sturdier against game updates: Find now looks up everything it uses in the game when the
  game starts. If an update changes something Find needs, only the parts that depend on
  it switch off and the rest keeps working; find.log says which parts are off.

1.2.22
- Works with the Enshrouded update of December 1, 2026: the glow stayed off, the skill
  search on the Skills pages found nothing, and the search box could keep the game's keys
  after it closed.
- Find now reads what you've unlocked and every recipe straight from the game's own tables,
  so the first search after joining a world is ready sooner and no longer searches the
  game's memory.
- The glow no longer draws over your character when you stand between the camera and the
  thing that glows.
- Shift+F no longer opens Find while you type in the chat or in another mod's text box.
- When Shift+F opens Find, the F no longer reaches the game as well.
- The mouse wheel scrolls Find's list instead of switching your hotbar slot behind it.
- A search opened in the inventory closes when the inventory closes.
- Shift+Esc closes the search, as Esc does.
- Comes with Greeneye Loader 1.2.5: installs with Vortex (Enshrouded extension 0.4.1 or
  newer) and runs on Linux (Steam Deck, Proton) as dinput8.dll: see
  greeneye\linux\LINUX.txt. Nothing changes on Windows.

1.2.21
Reported bug fixed:
- The frame rate dropped while anything glowed (59 to about 25 fps on HadToRegister's PC):
  for the compass stars Find looked up the game's window among all open windows several
  times a frame. It now remembers it. Thanks to HadToRegister for the test runs that
  found it.
- debug_fps_test counts real frames (1.2.20 logged four times the frame rate).
- Comes with Greeneye Loader 1.2.4, which can also run on Linux (Steam Deck, Proton) as
  dinput8.dll: see greeneye\linux\LINUX.txt. Nothing changes on Windows.

1.2.20
- New debug setting for frame rate drops while things glow: add the line
  debug_fps_test = 1 to find.ini. After a search Find then keeps the glow on for about
  two minutes, switches its parts off one at a time (pulse, HUD outline, compass
  markers, chests, NPCs and stations, 3D copies) and writes the frame rate of each to
  find.log. Stand still with the lit things in view, then post find.log.

1.2.19
- New debug setting for frame rate drops while things glow: add the line
  debug_deposit_glow = 1 to find.ini and Find lights chests, NPCs and stations exactly the
  way Quick Deposit lights its chests, in gold: no 3D copies, an outline on the HUD through
  walls. If the game runs smoothly with it, please tell us (added for HadToRegister's
  report).

1.2.18
- Skill search works however you open the Skills page: with H, or from the Skills tab of
  the Character, Backpack, Journal, World or any other menu page.
- Game updates: Find now reads where the game keeps item, recipe and menu data from the
  game itself when it starts, so an update that moves them no longer breaks Find.
- Recipes that make more than one item had their extra items read wrongly.
Reported bugs fixed:
- Shift+F did nothing on the Skills page opened from the menu's tabs (reported by Naft).

1.2.17
- Skill search works on the Reskill page too (the skill tree you get when resetting
  skills): Shift+F opens it, found skills pulse gold, and its hint bar shows the Find key.
Reported bugs fixed:
- Shift+F did nothing on the Reskill page (reported by Naft).

1.2.16
- New setting through_walls in find.ini: how lit chests, NPCs and stations show through
  walls. glow (the default) is the glowing 3D copy, icon a marker over each, lighter on
  the graphics card, silhouette an outline on the HUD. Try icon if your frame rate drops
  while things glow (added for HadToRegister's report).

1.2.15
- Search by effect: what a food or potion gives is searchable, so "oxygen" finds the foods
  with Maximum Oxygen (listed as "Effect: Maximum Oxygen"), and "stamina" or "mana" list
  everything that gives it. Dishes no chest holds light up the station or NPC that cooks
  them.
- Crafting menus: open a station or NPC that a search lit up, such as the Kitchen for a
  dish you searched for, and the found items in its recipe list glow gold for a few
  seconds, the same as in a chest.
- Opening a found station or NPC counts as reaching it: its glow ends, and its star leaves
  the compass and the map.
Reported bugs fixed:
- The frame rate dropped a lot while found chests were glowing: Find redid its highlight
  work thousands of times per frame instead of once (reported by HadToRegister).

1.2.14
- Search by item level: "level 55" finds items that are level 55 now or will be once fully
  upgraded, so Cutthroat Boots at 10/15 turn up under both "level 10" and "level 15". It
  works in the game's language too ("Stufe 55", "Niveau 55" ...).
- Found chests show as gold stars on the game's compass at the top of the screen, so you can
  see which way to go.
- With The Worst Map Mod 1.3.54 or newer, found chests show as gold stars on the World Map
  and the minimap too.
- Big bases: Find reads every chest of the base. Before, it stopped after the first 256
  containers, so chests in a large depot were never found. Opening the search is faster on
  big bases too.

Fixed:
- Clicking a line in the list could make your character attack: the click finds it now when
  you let go of the button.
- A search that found nothing left the previous search's chests glowing, so they looked like
  results.
- After Enter found nothing, the search box didn't take your typing until you pressed Enter
  a few more times.

Reported bugs fixed:
- Chests in very large bases, such as a Shroud Depot, weren't found (reported by
  VerySpecificDude).

1.2.13
- Partial matches: a search of several words also lists names that hold only some of them,
  lower in the list. "ring mana" lists the Mana rings first, then other rings.
- Exact match: a checkbox in the search box (Ctrl+E, or Y on a controller) lists only names
  that hold your whole text. Find remembers it, and the message line says how many results
  it hides. Rebind it with exact_key in find.ini.
- One click on a line in the list finds it. Tab, the arrow keys and Enter work as before.
- Chests and people show through walls in their real shape instead of a flat outline.
- The World Map's Find box (The Worst Map Mod 1.3.49) gets the Exact match checkbox too.
- Find keeps working when other mods (such as EML Tweaks) shift the game's internal
  numbering.

Fixed:
- Chests sometimes didn't light up after a search.
- Highlights shook and slid, with doubles snapping back into place.
- Some recipes you had unlocked showed as "not unlocked yet", such as Coconut Milk.
- On screens taller than 16:9 (such as 2560x1600), clicks in the search box landed below the
  line you pointed at.

1.2.12

Reported bugs fixed:
- On the Skills page, found skills didn't pulse and a single match didn't bring the view to
  it after you had changed world or server in the same session. The search itself still
  worked.

1.2.11
- Find searches the skill tree too: open the Skills page and press Shift+F (LB+X on a
  controller), then type part of a skill's name or of what it does, in your game's language.
  The skills found pulse gold for 5 seconds, and a single match brings the view to it.
- Categories are listed as well, such as Category: Guardian (19). Finding one lights that
  whole part of the tree.
- The Skills page's tip bar shows the Find key, and Esc there closes only the search.

1.2.10
- The Worst Map Mod's Find box works with Find again: with Find 1.2.9 installed, its list
  couldn't be hovered or clicked, and Tab typed a space. Update the map to 1.3.41 as well.
- A search keeps glowing while the World Map or another menu is open. Opening the map for
  more than 2 seconds used to end it.

1.2.9
- Controller support: hold LB and press X to open the search; the D-pad moves through the
  list, A finds and B closes. With nothing typed, Up and Down list everything in the base.
  Tested with an emulated controller, not yet on a real pad.
- Every key can be rebound, and any can take a controller button: hotkey, confirm_key,
  close_key, next_key, previous_key, up_key and down_key in find.ini.
- Key and button tips use the game's own look and show your current binding: the rebound key
  on a keyboard, the button icon on a controller.
Reported bugs fixed:
- Chests no longer showed through walls in 1.2.8: the lit chests' outlines weren't drawn.
  They are again.

1.2.8
- A game patch that only moves the game's code should no longer turn off the smooth chest
  outlines: they find the game's functions themselves.
- Find's log and the Greeneye Loader's (now 1.2.2) are written in the background, so a slow
  drive can't stall the game through them. This may help the freezes HadToRegister reported.

1.2.7
- Updated for the 4 November 2026 game patch (game build 1287369): chests glow through walls
  with smooth outlines again.
- Language: a Russian game can no longer get Ukrainian text, and Portuguese is recognised in
  every form.
Reported bugs fixed:
- The window in Ukrainian on a game set to Russian (reported by mrniced).

1.2.6
- Updated for the 3 November 2026 game patch (game build 1285601). The game's text box id
  changed, so after a search the game stayed in typing mode: menus couldn't be backed out
  of (for example after talking to an NPC), and search results couldn't be clicked. Find
  now reads that id from the game itself, so a patch can't break this the same way again.
- Chests glow through walls again: the smooth silhouette drawing was off after the patch.
- A search closed in the same instant it opened no longer leaves the game on its hidden
  screen with the HUD gone.
- find.log no longer grows without end: at 10 MB it rolls over into find.old.log.
Reported bugs fixed:
- Stuck in menus after a search (reported by bigeasier and spirevipp).
- No glow through walls, and search results couldn't be clicked (reported by Sh1On1).

1.2.5
- Updated for the 2 November 2026 game patch (game build 1283531). Find 1.2.4 did not
  recognise the patched game and switched itself off ("inactive" in find.log), so Shift+F
  did nothing.
- Things placed in your base are found too: searching "oven" lights up the ovens standing
  in the base, not only the Farmer who makes them. Stations, beds, torches and the like
  that no chest holds are suggested as "placed here" (with how many, if more than one).

1.2.4
- The hotkey opens the search every time, also from a programmable keypad or mouse macro:
  Find caught it only while it was held, so a very short press was often missed.
Reported bugs fixed:
- Shift+7 had to be pressed over and over to open the search (reported by webbj8150).

1.2.3
- Chests lit through walls are drawn as smooth see-through outlines instead of a blocky,
  pixelated image, and drawing them takes much less time each frame.

1.2.2
- Recipes you haven't unlocked yet are marked: the NPC or station still lights up, and the
  suggestion says "made here, not unlocked yet" (search "oven" before the Farmer can
  make one).

1.2.1
- The Construction Hammer is found by its name: as a Blueprint it was left out. Your
  hammers and their saved blueprints are one "Construction Hammer" entry; Decay and
  Overgrowth Tools and their shapes are grouped the same way.
- Summoning Staffs are one "Summoning Staff" entry instead of one per NPC.

1.2.0
- Crafters are found too: searching an item also lights the NPCs and crafting stations of
  your base that can make it (search "bandage" and your Hunter glows). Items no chest holds
  but your base can make are suggested as "can be made here".

1.1.10
- A chest that Find and Quick Deposit (or The Worst Map Mod) lit at the same time no
  longer stays outlined, in a mixed colour, after both glows end.

1.1.9
- Crafting stations are searched too: a seedbed's seedlings, a kiln's charcoal, a loom's
  linen and whatever else a station holds light it up like a chest. Planted bushes still
  stay out.

1.1.8
- Found chests light up again when another mod outlines things too (The Worst Map Mod's
  GG chest glow): Find no longer depends on being first in line for the game's highlight.

1.1.7
- Switching to another world without restarting the game no longer makes Find say
  "This base has no storage chests to search" in a base full of chests (a 1.1.6 bug).
Reported bugs fixed:
- No storage chests found after switching worlds.

1.1.6
- Planted bushes are no longer treated as chests. The flame altar counts their fruit toward
  crafting, so searching "hazelnut" lit up every Hazelnut bush in the base, and with many
  of them in view the game crashed.
- Crafting stations (spinning wheel, kiln, tanning station and the like) are no longer
  listed as chests in a base that has planted bushes.
- Through-wall chest outlines have a detail limit, so many outlines at once can no longer
  crash the game.
Reported bugs fixed:
- Game crash right after searching "hazelnut" (reported by Lomack).

1.1.5
- Works in a base whose altar lists no chests (a small flame altar): Find searches the
  storage chests inside the base instead of saying it has none.
Reported bugs fixed:
- "This base has no storage chests to search" with a chest in the base (reported by
  Andydark287).

1.1.4
- An NPC's Summoning Staff is found as "Summoning Staff" too: the game names it after the
  NPC ("Fenrig Mills, Jr."), so only the NPC's name found it. Find lists it as
  "Summoning Staff (Fenrig Mills, Jr.)".
Reported bugs fixed:
- Searching "summon" did not find Summoning Staffs (reported by HadToRegister).

1.1.3
- Fixed: in some bases a search missed items past a chest's first row and every chest not
  linked to the flame altar ("purple" found nothing although Purple Berries were in a
  chest). It happened when the base's first chest had only one row.
Reported bugs fixed:
- Search did not find Purple Berries stored in the base.

1.1.2
- Works alongside the XHL mods (Vein Mining, Area Harvest, Free Climbing and the others):
  with Find installed, their F10 settings menu was missing and Area Harvest did not start.
  Find now hooks only its own calls to the game functions they look up, never the
  functions themselves.
Reported bugs fixed:
- XHL mods (Vein Mining, Auto Harvest) stopped working and their F10 menu was missing with
  Find installed (reported by HadToRegister).

1.1.1
- Fixed: in a base where your game had not loaded the base's first chest yet (a large base,
  often on a server), every search found nothing. Find now tries every chest of the base,
  then your own backpack.
- Fixed: after switching worlds without restarting the game (your own world, then a server),
  Find searched the old world and found nothing.

1.1.0
- Runs through the Greeneye Loader (dbgcore.dll), shared with Quick Deposit, Continue and
  Auto Loot. find.ini and find.log now live in greeneye\find\.
- New settings in find.ini: glow_seconds (how long chests glow at most), near_meters (how
  close counts as reaching a chest) and near_seconds (how long a chest keeps glowing after
  you reach or open it). Raise near_seconds to keep chests lit while you walk between them.
- Found chests glow at most three minutes by default (was five).
- The found items inside a chest glow only the first time you open it.
Reported bugs fixed and requests:
- Items glowed again every time a chest was reopened (reported by Dacrenzio).
- Chests should stay highlighted longer (requested by HadToRegister).

1.0.2
- Works with Creative Mode. Find 1.0.1 switched itself off next to it ("signature not
  found: LocaText" in find.log); it now finds the game functions Creative Mode hooks and
  chains onto its hooks.
- Finds a game function another mod has already hooked by the code behind that mod's
  hook, so load order between mods matters less.
- Inside a base without storage chests, Find says "This base has no storage chests to
  search." instead of claiming you are not in a base.
- Outside a base the search field is switched off; Enter or Esc closes it.
Reported bugs fixed:
- Find inactive next to Creative Mode (reported by Dacrenzio, cnrat and Bigdaddy2I42).
- "Not in a base" shown in a base that has no storage chests (reported by GreeneyeDS).

1.0.1
- Esc hands the keyboard back to the game.

1.0.0
- First release.

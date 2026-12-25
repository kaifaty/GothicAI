# Live world behind the main menu

## How it works now

**What it does.** The main menu shows a place of the world its package names, in Gothic a place of NEWWORLD with the hero in it instead of `STARTSCREEN.TGA`. The place is one of ten, random at every launch. The menu opens at once on a dark screen. The world loads on a thread of its own and fades in when it is ready and the hero stands in his pose. The fade counts the time of that world, not the clock, so a long first frame does not eat it. If it cannot be loaded, the menu shows `STARTSCREEN.TGA` and the log says why (`menu world: ...`).

A place sets the hero's point, the direction behind him, the hour and his pose. The hour stands still while the menu is open. The weather, the light and the picture settings are the engine's own. The sun of this engine goes down at 21:33, so the sunsets are set to 21:30. In the original game, where the places were chosen, the same light is at 18:25. In this engine it rises at 4:45, the dawns are set between 5:06 and 5:18. Four places are at sunset, three at dawn, three at night (23:00), and the name says which.

The hero stands in the right half of the frame, full height, unarmed, in his starting clothes, facing the camera. The camera is counted from the spot where he really stands. The world has no other inhabitants.

**Who decides.** The package of the game, in the screen of its menu (`ui/*.json`, [schema](../sdk/v4/schemas/ui.schema.json)). The engine knows no place, hour or title.

| Field of `ui_screens[]` | Meaning |
|---|---|
| `back_world` | the world behind the screen |
| `back_scenes` | its places: `id`, `at` (cm), `look` (degrees), `hour`, optional `character`, `pose` (`enter` and `hold` animations) and `camera` (`back`, `side`, `up`, `pitch`); one comes up at random |
| `layout_outgame` | `"column"`: the title and the rows on the left. `"window"`: a window in the middle. `""`: the theme of the screen |
| `title` | the name over the column |

For `base_gothic` the converter writes them: [`common/import/basegothic_menuscenes.cpp`](../OpenGothic/common/import/basegothic_menuscenes.cpp). A package without these fields has the picture and the look it had before. A mod changes them by a patch of `ui_screens`. A patch of `theme_id`, of the theme itself, of `back_tex` or of the `texture` of a node takes the screen out of the layout, because the layout has colours of its own and no pictures; it can set `layout_outgame` after that.

**The look.** The column has a dark gradient on the left, the title, the rows. Options, saves and questions open as a window in the middle. Sizes are pixels of a screen 1080 high and grow with it. Unavailable rows are dim. The mouse chooses a row, presses the arrows of a choice and drags a slider; the keys work as before. The rows, their values and actions still come through `SystemScreens`. A text of the screen itself has one place, the title of a window, over its rows; a column has rows without values. A screen with anything the layout has no place for is painted in its theme (`FrontMenu::placesAll`), so nothing a mod shows is lost. In a game the menu keeps the original look.

**The font.** The font is [Kurale](https://github.com/google/fonts/tree/main/ofl/kurale) under the [SIL Open Font License](../assets/engine-core/fonts/Kurale-OFL.txt), `assets/engine-core/fonts/Kurale-Regular.ttf`, compiled into the game. Without the file the menu uses Palatino Linotype or Georgia of Windows, and with none of them it keeps the original look. The log names the font (`menu font: ...`). `OPENGOTHIC_MENU_FONT=<file>` tries another one.

**It is not a game.** The loader keeps the world (`GameSession::Scenery`) and never puts it into the game's slot: `Gothic::world()`, `player()` and `gameSession()` are null, `isInGame()` is false. The renderer gets the view, the camera, the clock and the rain from `GameServices`. The packages are read without their scripts (`ModHostConfig::scripts`), so no mod runs, and none gets `modkit:world_loaded` before a new game. There are no start triggers, story, society, inhabitants or sound, and a step of this world has no rules and no mods: only physics, animation and effects. Nobody enters its zones, nothing in it is triggered and nobody loses health (`World::isScenery`), so a character may stand in a zone of damage, in a portal or in deep water. Films, chapter screens and zone music are held back.

**Modules.**
- [`common/ui/menuscenes.*`](../OpenGothic/common/ui/menuscenes.h): the camera of a place, the choice.
- [`common/ui/menuhero.*`](../OpenGothic/common/ui/menuhero.h): puts the character in his place, holds his pose and the camera.
- [`common/ui/menubackdrop.*`](../OpenGothic/common/ui/menubackdrop.h): the loading thread, its cancellation, a step of the world, the fade. It owns the session until a game starts. `Gothic` owns the object, `MainWindow::tickMenuBackdrop` steps it although the menu holds the pause.
- [`common/ui/frontmenu.*`](../OpenGothic/common/ui/frontmenu.h): the look and the places under the mouse. `GameMenu` owns it. `frontdraw.*` draws the lines and ornament, `frontfont.*` the letters.
- `GameSession(file, Scenery)` builds the session, `tickScenery` steps it.

**New game, loading, exit.** The backdrop goes first: a load in progress stops at its next checkpoint and the thread is joined, so two worlds never load at once. One lock in `MenuBackdrop` guards the thread, its join and the session, so the window and the loader of a game may cancel at the same time. The options may be changed during the load: `Settings` guards its values with a lock and returns strings by value, the physics flags are published as whole sets that never change (`Settings::physicsFlags`), a world reads one set for its whole load, and world objects compare `Settings::revision()` instead of subscribing to `onSettingsChanged` from the loading thread.

**How to disable.** `OPENGOTHIC_MENU_WORLD=0`. `OPENGOTHIC_MENU_SCENE=<name>` picks a place: `lighthouse-sunset`, `falls-sunset`, `lake-dawn`, `harbour-night`, `harbour-dawn`, `pier-sunset`, `stones-sunset`, `monastery-dawn`, `shore-night`, `lighthouse-night`. An unknown name gives a random place.

**Checks.** `gothic-menu-scenes-test` covers the camera, the choice, the description in a package, wrong descriptions, and that the data of a package is read without its scripts. `gothic-modkit-ui-contract` covers what a layout has a place for, `gothic-hot-path-contract` a zone and the health in the world behind the menu and in a game, `gothic-settings-test` a thread that reads the physics flags while the options change them. `content-convert --self-test` covers the places and hours of `base_gothic`. The look is checked by pictures of the menu window with each `OPENGOTHIC_MENU_SCENE`.

**Limitations.**
- The description changed the format of the base: the engine refuses an older one until the game is converted again.
- The layouts know rows, values, one title and the fields of a save. A screen with other kinds of rows, or a column with a text or a value, is painted in its theme.
- Only at launch. After a game ends into the menu, or a load fails, the menu shows its picture.
- Not in benchmarks, and not in the start menu of standalone games (`common/ui/standalonemenu.*`), which is not a `ui_screens` menu.
- Starting a game right after launch waits for the next checkpoint of the backdrop's load.

## Plan and log

- 2026-12-24. First version.
- 2026-12-24. Timing on an RTX 4070 at 1920×1080, three runs each way: the menu is drawn after 1.2 s with and without the world (one run without it took 1.5 s). The world replaces the picture 4.3 s after the menu is ready, 14.9 s on the first cold load. The swap holds the window for at most 0.1 s.
- 2026-12-24. The hero, the hour of a place and an empty world were added, and the menu got its own look. The sunset was moved to 21:30 after a series of pictures: at 18:25 this engine still has full daylight, at 21:40 the warm light is gone.
- 2026-12-24. Kurale added. The harbour, the monastery and the lake moved from sunset to dawn, chosen by pictures of all seven sunsets at 4:51 and 5:18 and of these three at 5:07 and 5:36. To give a sunset back, set its hour to 21.5 and rename the place to `-sunset`.
- 2026-12-25. After the review: the world left the slot of the game and lost its scripts and events, the places, the title and the choice of a layout moved from C++ to the package, one lock got the loading thread.
- 2026-12-25. Measured on Windows 11, RTX 4070, 1920x1080, from the click on a new game to `modkit:world_loaded` (2-3 runs each): 3.0 s with `OPENGOTHIC_MENU_WORLD=0`, 3.1 s while the world behind the menu is still loading, 2.7 s when it is ready. Highest private memory seen: 2.60, 2.68 and 2.65 GB; video memory 1.54, 1.55 and 1.57 GB. The world is ready 1.6 s after its start with warm caches. A mod that counts got nothing in the menu and one `modkit:world_loaded` after the click.
- 2026-12-25. At the first launch after a conversion the fade ended before the hero had come down to the ground. Now the screen is dark until he stands in his pose, 3 s at most.
- 2026-12-25. After the second review: the physics flags became whole sets (ThreadSanitizer: 5 races before, none after), the zones and triggers of the world behind the menu stand still (a hero put on the spears of the thieves' island died there in the menu), a screen with anything of a mod the layout has no place for returns to its theme.

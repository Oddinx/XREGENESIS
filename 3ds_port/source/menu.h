#pragma once

#include <3ds.h>

enum MenuScreen { MENU_TITLE, MENU_STAGE_SELECT };
enum MenuEvent { MENU_EVENT_NONE, MENU_EVENT_OPEN_SELECT, MENU_EVENT_OPEN_TITLE, MENU_EVENT_LAUNCH_INTRO, MENU_EVENT_LAUNCH_FIRE, MENU_EVENT_LAUNCH_SWAMP, MENU_EVENT_LAUNCH_SNOW, MENU_EVENT_LAUNCH_DESERT, MENU_EVENT_LAUNCH_TRAIN, MENU_EVENT_LAUNCH_AIR, MENU_EVENT_LAUNCH_WATER, MENU_EVENT_LAUNCH_SPACE, MENU_EVENT_LAUNCH_SIGMA1, MENU_EVENT_LAUNCH_SIGMA2, MENU_EVENT_LAUNCH_SIGMA3, MENU_EVENT_LAUNCH_SIGMA4, MENU_EVENT_OPEN_OPTIONS };

extern bool menuLegacyStageSelect;

// Loads ui_menu.t3x (the only menu VRAM). menuUnload is null-safe and may be called twice.
bool menuLoad();
void menuUnload();
bool menuLoaded();
// Shows a screen with a fade in and switches the menu music.
void menuShow(MenuScreen screen);
// One 60 Hz step. dx/dy are -1, 0 or 1 edge moves from the Circle Pad. A MenuEvent
// is returned once the fade to black has finished.
MenuEvent menuUpdate(u32 down, int dx, int dy);
void menuDraw();

#pragma once

#include <3ds.h>
#include <citro2d.h>
#include "loc.h"

enum DialogSpeaker { DLG_VILE = 0, DLG_X = 1, DLG_ZERO = 2, DLG_X_CLOSED = 3, DLG_ARSON = 4, DLG_CAIN, DLG_BOG, DLG_TUNDRION, DLG_SUBTERRA, DLG_RAIL_RACCOON, DLG_SKYBLADE, DLG_HYDRO, DLG_STELLAR, DLG_SIGMA, DLG_SIGMA_WOLF };

struct DialogLine { int speaker; LocKey key; };

bool dialogLoad();
void dialogExit();
bool dialogSkipsStory();
// Starts a conversation. The lines must stay valid until it ends.
void dialogStart(const DialogLine* lines, int count, int delayTicks = 0);
void dialogSetWolfPortrait(C2D_Image idle, C2D_Image talk);
void dialogReset();
bool dialogActive();
inline bool dialogIsActive() { return dialogActive(); }
// True once the last line was dismissed, until the next dialogStart or dialogReset.
bool dialogFinished();
bool dialogFinished(const DialogLine* lines);
// True while the given speaker's line is actively typing.
bool dialogSpeakerTalking(int speaker);
// One simulation step (60 per second): typing, SFX, animations.
void dialogUpdate();
// A or B completes the line or advances. Returns true when the press was used.
bool dialogInput(u32 down);
void dialogDraw(float viewX, float viewY, float viewWidth, float viewHeight);

// The same bitmap font for small labels outside dialogue.
int dialogLabelWidth(const char* text);
int dialogLabelLength(const char* text);
void dialogDrawLabel(const char* text, int x, int y, float depth, u32 color, int shown = -1);
int dialogLabelRows(const char* text, int width);
void dialogDrawParagraph(const char* text, int x, int y, int width, int stride, float depth,
                         u32 color, bool center = false, int shown = -1);
void dialogDrawAchievementPanel(int frame, int x, int y, float depth);

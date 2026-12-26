#pragma once

#include <3ds.h>
#include <citro2d.h>

enum DialogSpeaker { DLG_VILE = 0, DLG_X = 1, DLG_ZERO = 2, DLG_X_CLOSED = 3, DLG_ARSON = 4, DLG_CAIN, DLG_BOG, DLG_TUNDRION, DLG_SUBTERRA, DLG_RAIL_RACCOON, DLG_SKYBLADE, DLG_HYDRO, DLG_STELLAR, DLG_SIGMA, DLG_SIGMA_WOLF };

struct DialogLine { int speaker; const char* text; };

bool dialogLoad();
void dialogExit();
// Starts a conversation. The lines must stay valid until it ends.
void dialogStart(const DialogLine* lines, int count, int delayTicks = 0);
void dialogSetWolfPortrait(C2D_Image idle, C2D_Image talk);
void dialogReset();
bool dialogActive();
inline bool dialogIsActive() { return dialogActive(); }
// True once the last line was dismissed, until the next dialogStart or dialogReset.
bool dialogFinished();
// True while the given speaker's line is actively typing.
bool dialogSpeakerTalking(int speaker);
// One simulation step (60 per second): typing, SFX, animations.
void dialogUpdate();
// A or B completes the line or advances. Returns true when the press was used.
bool dialogInput(u32 down);
void dialogDraw(float viewX, float viewY, float viewWidth, float viewHeight);

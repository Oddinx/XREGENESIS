#pragma once

// Temporary startup trace. Frame numbers are zero outside the traced frames.
bool bootLogActive();
unsigned bootLogFrame();
void bootLog(const char* format, ...) __attribute__((format(printf, 1, 2)));

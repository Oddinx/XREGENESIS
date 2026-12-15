#pragma once
/* Windows transport for the Calico mutex API. See calico/system/thread.h. */
#include <windows.h>

typedef struct Mutex {
    SRWLOCK value;
} Mutex;

void mutexLock(Mutex* mutex);
void mutexUnlock(Mutex* mutex);

#pragma once
/* Windows transport for the Calico condition variable API. */
#include "mutex.h"

typedef struct CondVar {
    CONDITION_VARIABLE value;
} CondVar;

void condvarSignal(CondVar* condvar);
void condvarWait(CondVar* condvar, Mutex* mutex);

/* Native cooperative game tasks using libctru threads.
 * Mirrors native/dsi/n05_tasks.c for Nintendo 3DS; no Calico, no PS1 CPU.
 * AGPL-3.0. */
#include "x4_game_tasks.h"
#include <3ds/thread.h>
#include <3ds/synchronization.h>
#include <3ds/svc.h>
#include <assert.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

enum { SLOTS = 4, STACK_BYTES = 32768, GUARD_BYTES = 64 };

typedef struct {
    Thread worker;
    CondVar wake;
    jmp_buf restart_point;
    void (*entry)(void);
    int permit, finished, restart, replace_current;
    unsigned id;
    unsigned char canary[GUARD_BYTES];
} NativeTask;

static NativeTask tasks[SLOTS];
static struct GameThread game_tasks[SLOTS];
static LightLock gate;
static CondVar scheduler_wake;
static int initialized, current = -1;
struct GameThread* D_801F8300;

static void guard(int slot) {
    for (int i = 0; i < GUARD_BYTES; ++i) {
        assert(tasks[slot].canary[i] == 0xa5);
    }
}

static void await_permit(NativeTask* t, int notify) {
    LightLock_Lock(&gate);
    if (notify) {
        t->finished = 1;
        CondVar_Signal(&scheduler_wake);
    }
    while (!t->permit) {
        CondVar_Wait(&t->wake, &gate);
    }
    t->permit = 0;
    LightLock_Unlock(&gate);
}

static void worker(void* arg) {
    NativeTask* t = (NativeTask*)arg;
    await_permit(t, 0);
    for (;;) {
        (void)setjmp(t->restart_point);
        t->restart = 0;
        t->replace_current = 0;
        if (t->entry) {
            t->entry();
        }
        game_tasks[t->id].state = 0;
        await_permit(t, 1);
    }
}

void mmx4_pc_threads_init(void) {
    assert(current == -1);
    memset(game_tasks, 0, sizeof game_tasks);
    if (!initialized) {
        s32 prio = 0x30;
        svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
        LightLock_Init(&gate);
        CondVar_Init(&scheduler_wake);
        for (unsigned i = 0; i < SLOTS; ++i) {
            NativeTask* t = &tasks[i];
            t->id = i;
            memset(t->canary, 0xa5, GUARD_BYTES);
            CondVar_Init(&t->wake);
            t->worker = threadCreate(worker, t, STACK_BYTES, prio, -2, false);
            assert(t->worker != NULL);
        }
        initialized = 1;
    }
    for (unsigned i = 0; i < SLOTS; ++i) {
        tasks[i].entry = NULL;
        tasks[i].restart = 1;
    }
    D_801F8300 = &game_tasks[0];
}

struct GameThread* mmx4_pc_thread_slot(int slot) {
    assert((unsigned)slot < SLOTS);
    return &game_tasks[slot];
}

void mmx4_pc_thread_create(int slot, void (*entry)(void)) {
    assert((unsigned)slot < SLOTS);
    tasks[slot].entry = entry;
    tasks[slot].restart = 1;
    if (current == slot) {
        tasks[slot].replace_current = 1;
    }
    game_tasks[slot].state = 2;
}

void mmx4_pc_thread_run(int slot) {
    assert(initialized && current == -1 && (unsigned)slot < SLOTS);
    NativeTask* t = &tasks[slot];
    if (!t->entry || game_tasks[slot].state == 0) {
        return;
    }
    guard(slot);
    LightLock_Lock(&gate);
    current = slot;
    D_801F8300 = &game_tasks[slot];
    t->finished = 0;
    t->permit = 1;
    CondVar_Signal(&t->wake);
    while (!t->finished) {
        CondVar_Wait(&scheduler_wake, &gate);
    }
    current = -1;
    LightLock_Unlock(&gate);
    guard(slot);
}

void mmx4_pc_thread_yield(void) {
    assert((unsigned)current < SLOTS);
    NativeTask* t = &tasks[current];
    await_permit(t, 1);
    if (t->restart) {
        longjmp(t->restart_point, 1);
    }
}

void mmx4_pc_thread_close(void) {
    assert((unsigned)current < SLOTS);
    NativeTask* t = &tasks[current];
    game_tasks[current].state = t->replace_current ? 2 : 0;
    t->restart = 1;
    mmx4_pc_thread_yield();
    abort();
}

void mmx4_pc_thread_replace(void (*entry)(void)) {
    assert((unsigned)current < SLOTS && entry);
    NativeTask* t = &tasks[current];
    t->entry = entry;
    t->restart = 1;
    game_tasks[current].state = 2;
    mmx4_pc_thread_yield();
    abort();
}

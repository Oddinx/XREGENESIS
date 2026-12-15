#pragma once
/* Windows transport for the Calico thread API.
 *
 * native/dsi/n05_tasks.c is written against the Calico ARM9 SDK. The DSi
 * build links the real SDK; the Windows host tools link this Win32
 * transport instead. The API surface and the semantics of the cooperative
 * handoff are identical.
 */
#include <windows.h>
#include <stddef.h>

typedef int (*ThreadFunc)(void*);

typedef struct Thread {
    HANDLE handle;
    ThreadFunc entry;
    void* arg;
} Thread;

#define MAIN_THREAD_PRIO 28

void threadPrepare(Thread* thread, ThreadFunc entry, void* arg, void* stack_top, unsigned char priority);
void threadAttachLocalStorage(Thread* thread, void* storage);
void threadStart(Thread* thread);

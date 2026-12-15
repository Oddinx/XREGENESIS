/* Windows implementation of the Calico thread, mutex and condition variable
 * API used by native/dsi/n05_tasks.c.
 *
 * The DSi build links the real Calico ARM9 SDK; the Windows host tools link
 * this Win32 transport instead, so that the offline atlas renderer can run
 * on this machine without a Linux SDK or a POSIX threading layer. */
#include <calico/system/thread.h>
#include <calico/system/mutex.h>
#include <calico/system/condvar.h>
#include <assert.h>

void threadPrepare(Thread* thread, ThreadFunc entry, void* arg, void* stack_top, unsigned char priority)
{
    (void)stack_top;
    (void)priority;
    thread->entry = entry;
    thread->arg = arg;
    thread->handle = NULL;
}

/* Win32 threads get their own stack and their own libc TLS automatically. */
void threadAttachLocalStorage(Thread* thread, void* storage)
{
    (void)thread;
    (void)storage;
}

static DWORD WINAPI calico_thread_trampoline(LPVOID pointer)
{
    Thread* thread = (Thread*)pointer;
    thread->entry(thread->arg);
    return 0;
}

void threadStart(Thread* thread)
{
    thread->handle = CreateThread(NULL, 0, calico_thread_trampoline, thread, 0, NULL);
    assert(thread->handle != NULL);
}

void mutexLock(Mutex* mutex)
{
    AcquireSRWLockExclusive(&mutex->value);
}

void mutexUnlock(Mutex* mutex)
{
    ReleaseSRWLockExclusive(&mutex->value);
}

void condvarSignal(CondVar* condvar)
{
    WakeConditionVariable(&condvar->value);
}

void condvarWait(CondVar* condvar, Mutex* mutex)
{
    SleepConditionVariableSRW(&condvar->value, &mutex->value, INFINITE, 0);
}

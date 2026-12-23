#ifndef MP_WORKER_HOST_SYNC_H
#define MP_WORKER_HOST_SYNC_H
/* Threads and events for the render worker test, on Windows or POSIX. */
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
typedef void HostEvent;
typedef struct { HANDLE handle; void (*run)(void*); void *arg; } HostThread;
static inline HostEvent *host_event_new(int manual_reset) {
    HANDLE e=CreateEvent(NULL,manual_reset,FALSE,NULL); assert(e); return e;
}
static inline void host_event_free(HostEvent *e) { CloseHandle(e); }
static inline void host_event_set(HostEvent *e) { int ok=SetEvent(e); assert(ok); (void)ok; }
/* False when nothing signalled the event for ten seconds. */
static inline int host_event_wait(HostEvent *e) { return WaitForSingleObject(e,10000)==WAIT_OBJECT_0; }
static DWORD WINAPI host_thread_entry(LPVOID p) { HostThread *t=p; t->run(t->arg); return 0; }
static inline void host_thread_start(HostThread *t,void (*run)(void*),void *arg) {
    t->run=run; t->arg=arg; t->handle=CreateThread(NULL,0,host_thread_entry,t,0,NULL); assert(t->handle);
}
static inline void host_thread_join(HostThread *t) {
    DWORD result=WaitForSingleObject(t->handle,10000); assert(result==WAIT_OBJECT_0); (void)result;
    CloseHandle(t->handle);
}
static inline void host_thread_exit(void) { ExitThread(1); }
static inline uint64_t host_ticks(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
static inline uint64_t host_tick_frequency(void) { LARGE_INTEGER t; QueryPerformanceFrequency(&t); return t.QuadPart; }
#else
#include <pthread.h>
#include <time.h>
typedef struct { pthread_mutex_t lock; pthread_cond_t changed; int set,manual_reset; } HostEvent;
typedef struct { pthread_t thread; void (*run)(void*); void *arg; } HostThread;
static inline HostEvent *host_event_new(int manual_reset) {
    HostEvent *e=calloc(1,sizeof(*e)); assert(e);
    pthread_mutex_init(&e->lock,NULL); pthread_cond_init(&e->changed,NULL);
    e->manual_reset=manual_reset; return e;
}
static inline void host_event_free(HostEvent *e) {
    pthread_cond_destroy(&e->changed); pthread_mutex_destroy(&e->lock); free(e);
}
static inline void host_event_set(HostEvent *e) {
    pthread_mutex_lock(&e->lock); e->set=1;
    pthread_cond_broadcast(&e->changed); pthread_mutex_unlock(&e->lock);
}
/* False when nothing signalled the event for ten seconds. */
static inline int host_event_wait(HostEvent *e) {
    struct timespec limit; clock_gettime(CLOCK_REALTIME,&limit); limit.tv_sec+=10;
    pthread_mutex_lock(&e->lock);
    while(!e->set && !pthread_cond_timedwait(&e->changed,&e->lock,&limit)) {}
    int signalled=e->set; if(!e->manual_reset) e->set=0;
    pthread_mutex_unlock(&e->lock); return signalled;
}
static void *host_thread_entry(void *p) { HostThread *t=p; t->run(t->arg); return NULL; }
static inline void host_thread_start(HostThread *t,void (*run)(void*),void *arg) {
    t->run=run; t->arg=arg;
    int error=pthread_create(&t->thread,NULL,host_thread_entry,t); assert(!error); (void)error;
}
/* No time limit here; test_render_worker.py stops a test that hangs. */
static inline void host_thread_join(HostThread *t) {
    int error=pthread_join(t->thread,NULL); assert(!error); (void)error;
}
static inline void host_thread_exit(void) { pthread_exit(NULL); }
static inline uint64_t host_tick_frequency(void) { return 1000000000; }
static inline uint64_t host_ticks(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000000000+(uint64_t)t.tv_nsec;
}
#endif
#endif

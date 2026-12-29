/* The console calls card_storage.c uses. No thread can be created, so every
 * SD write happens at once. */
#ifndef CARD_TEST_3DS_H
#define CARD_TEST_3DS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef int32_t s32;
typedef uint64_t u64;
typedef void* Thread;
typedef int LightLock, LightEvent;
enum { RESET_ONESHOT, RESET_STICKY };
#define CUR_THREAD_HANDLE 0
#define SYSCLOCK_ARM11 268111856ull
static inline void LightLock_Init(LightLock* l) { (void) l; }
static inline void LightLock_Lock(LightLock* l) { (void) l; }
static inline void LightLock_Unlock(LightLock* l) { (void) l; }
static inline void LightEvent_Init(LightEvent* e, int reset) { (void) e; (void) reset; }
static inline void LightEvent_Signal(LightEvent* e) { (void) e; }
static inline void LightEvent_Clear(LightEvent* e) { (void) e; }
static inline void LightEvent_Wait(LightEvent* e) { (void) e; }
static inline void svcGetThreadPriority(s32* p, int thread) { (void) p; (void) thread; }
static inline Thread threadCreate(void (*f)(void*), void* arg, size_t stack, int priority, int core, bool detached)
{
    (void) f; (void) arg; (void) stack; (void) priority; (void) core; (void) detached;
    return NULL;
}
static inline u64 svcGetSystemTick(void) { return 0; }
static inline u64 osGetTime(void) { return 4000000000000ull; }
typedef uint32_t u32;
typedef int32_t Result;
#define R_SUCCEEDED(r) ((r) >= 0)
#define R_FAILED(r) ((r) < 0)
static inline Result acInit(void) { return -1; }
static inline void acExit(void) {}
static inline Result ACU_GetStatus(u32* out) { (void) out; return -1; }
static inline Result ACU_GetWifiStatus(u32* out) { (void) out; return -1; }
typedef struct { uint8_t network_state; } osSharedConfig_s;
static osSharedConfig_s shared_config __attribute__((unused));
#define OS_SharedConfig (&shared_config)
#endif

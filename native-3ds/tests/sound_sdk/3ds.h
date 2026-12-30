#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef uint8_t u8;
typedef uint32_t u32;
typedef int32_t Result;
#define R_SUCCEEDED(r) ((r)>=0)
#define R_FAILED(r) ((r)<0)
Result ptmuInit(void);
void ptmuExit(void);
Result PTMU_GetShellState(u8*);
void aptSetSleepAllowed(bool);
void aptSetHomeAllowed(bool);
bool aptCheckHomePressRejected(void);
typedef enum { NDM_EXCLUSIVE_STATE_INFRASTRUCTURE = 1 } ndmExclusiveState;
Result ndmuInit(void);
void ndmuExit(void);
Result NDMU_EnterExclusiveState(ndmExclusiveState);
Result NDMU_LeaveExclusiveState(void);
Result NDMU_LockState(void);
Result NDMU_UnlockState(void);
Result acInit(void);
void acExit(void);
Result ACU_GetStatus(u32*);
Result ACU_GetWifiStatus(u32*);
typedef struct { u8 network_state; } osSharedConfig_s;
extern osSharedConfig_s shared_config;
#define OS_SharedConfig (&shared_config)

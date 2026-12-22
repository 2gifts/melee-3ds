#include <stdint.h>
#include <stdbool.h>
typedef uint8_t u8;
typedef int32_t Result;
#define R_SUCCEEDED(r) ((r)>=0)
#define R_FAILED(r) ((r)<0)
Result ptmuInit(void);
void ptmuExit(void);
Result PTMU_GetShellState(u8*);
void aptSetSleepAllowed(bool);

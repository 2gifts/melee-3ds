/* The SDK card types and values card.c uses, with fixed-width integers
 * (the decomp's s32 is a long, 64 bits on some hosts). */
#ifndef CARD_TEST_CARD_H
#define CARD_TEST_CARD_H
#include <stddef.h>
#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t s32;
#define CARD_FILENAME_MAX 32
#define CARD_MAX_FILE 127
#define CARD_ICON_MAX 8
#define CARD_NUM_SYSTEM_BLOCK 5
#define CARD_READ_SIZE 512
#define CARD_ATTR_PUBLIC 4u
#define CARD_STAT_SPEED_FAST 1
enum {
    CARD_RESULT_READY = 0, CARD_RESULT_BUSY = -1, CARD_RESULT_NOCARD = -3, CARD_RESULT_NOFILE = -4,
    CARD_RESULT_IOERROR = -5, CARD_RESULT_EXIST = -7, CARD_RESULT_NOENT = -8, CARD_RESULT_INSSPACE = -9,
    CARD_RESULT_NOPERM = -10, CARD_RESULT_LIMIT = -11, CARD_RESULT_NAMETOOLONG = -12,
    CARD_RESULT_FATAL_ERROR = -128,
};
typedef void (*CARDCallback)(s32 chan, s32 result);
typedef struct CARDFileInfo { s32 chan, fileNo, offset, length; u16 iBlock; } CARDFileInfo;
typedef struct CARDDir {
    u8 gameName[4], company[2], _padding0, bannerFormat, fileName[CARD_FILENAME_MAX];
    u32 time, iconAddr;
    u16 iconFormat, iconSpeed;
    u8 permission, copyTimes;
    u16 startBlock, length;
    u8 _padding1[2];
    u32 commentAddr;
} CARDDir;
typedef struct CARDStat {
    char fileName[CARD_FILENAME_MAX];
    u32 length, time;
    u8 gameName[4], company[2], bannerFormat;
    u32 iconAddr;
    u16 iconFormat, iconSpeed;
    u32 commentAddr, offsetBanner, offsetBannerTlut, offsetIcon[CARD_ICON_MAX], offsetIconTlut, offsetData;
} CARDStat;
void OSReport(const char* format, ...);
#endif

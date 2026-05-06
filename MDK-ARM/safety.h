#ifndef __SAFETY_H
#define __SAFETY_H

#include "stm32f4xx_hal.h"

/* ?????? */
#define BOOT_COLD     0xAA
#define BOOT_WARM     0x55
#define BOOT_UNKNOWN  0xFF

/* ???? */
typedef enum {
    SYS_INIT = 0,
    SYS_NORMAL,
    SYS_SETTING,
    SYS_ERROR,
    SYS_SAFE_MODE
} SystemState_t;

/* ?????? */
typedef struct {
    uint8_t key_history[10];     // ????
    uint8_t display_buffer[8];   // ????
    uint16_t checksum;           // ???
    uint8_t boot_count;          // ????
    uint32_t magic_number;       // ??
} SafeData_t;

/* ???? */
uint8_t CheckBootType(void);
uint8_t IsColdBoot(void);
uint8_t SystemSelfTest(void);
void Safety_Init(void);
uint8_t Safety_Monitor(void);
void Periodic_Safety_Check(void);
void EnterSafeMode(void);
void System_Reset(void);
uint8_t Validate_KeyInput(void);

#endif
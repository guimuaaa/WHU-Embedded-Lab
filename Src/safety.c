#include "safety.h"
#include "zlg7290.h"
#include <string.h>
extern I2C_HandleTypeDef hi2c1;
/* ?????RAM???????? */
#define SAFE_DATA_PRIMARY    ((SafeData_t*)0x20001000)
#define SAFE_DATA_BACKUP1    ((SafeData_t*)0x20002000)
#define SAFE_DATA_BACKUP2    ((SafeData_t*)0x20003000)

/* ???? */
#define MAGIC_NUMBER         0x5A5A5A5A

/* ???? */
__IO uint8_t boot_type = BOOT_UNKNOWN;
SafeData_t* current_safe_data;

/* ????? */
static uint16_t Calculate_Checksum(uint8_t* data, uint32_t len) {
    uint16_t crc = 0xFFFF;
    for(uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for(uint8_t j = 0; j < 8; j++) {
            if(crc & 0x0001) {
                crc = (crc >> 1) ^ 0xA001;
            } else {
                crc >>= 1;
            }
        }
    }
    return crc;
}

/* ?????? */
uint8_t CheckBootType(void) {
    // ??RAM?????????
    if (SAFE_DATA_PRIMARY->magic_number == MAGIC_NUMBER &&
        SAFE_DATA_PRIMARY->checksum == 
        Calculate_Checksum((uint8_t*)SAFE_DATA_PRIMARY, 
                          sizeof(SafeData_t)-2)) {
        boot_type = BOOT_WARM;
    } else {
        boot_type = BOOT_COLD;
    }
    return boot_type;
}

/* ???? */
uint8_t SystemSelfTest(void) {
    uint8_t result = 1;
    
    // 1. ??I2C??
    uint8_t test_buf[1];
    if (HAL_I2C_Mem_Read(&hi2c1, 0x71, 0x00, 
                        I2C_MEMADD_SIZE_8BIT, 
                        test_buf, 1, 100) != HAL_OK) {
        result = 0;
    }
    
    // 2. ??????
    // 3. ????
    // 4. ????
    
    return result;
}

/* ????? */
void Safety_Init(void) {
    if (boot_type == BOOT_COLD) {
        // ???:???????
        memset(SAFE_DATA_PRIMARY, 0, sizeof(SafeData_t));
        SAFE_DATA_PRIMARY->magic_number = MAGIC_NUMBER;
        SAFE_DATA_PRIMARY->boot_count = 1;
    } else {
        // ???:????
        SAFE_DATA_PRIMARY->boot_count++;
    }
    
    // ?????
    SAFE_DATA_PRIMARY->checksum = 
        Calculate_Checksum((uint8_t*)SAFE_DATA_PRIMARY, 
                          sizeof(SafeData_t)-2);
    
    current_safe_data = SAFE_DATA_PRIMARY;
    
    // ????
    memcpy(SAFE_DATA_BACKUP1, SAFE_DATA_PRIMARY, sizeof(SafeData_t));
    memcpy(SAFE_DATA_BACKUP2, SAFE_DATA_PRIMARY, sizeof(SafeData_t));
}
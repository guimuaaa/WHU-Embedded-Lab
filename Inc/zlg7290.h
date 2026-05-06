#ifndef __ZLG7290_H
#define __ZLG7290_H

#include "stm32f4xx_hal.h"

/* ZLG7290 ???? */
#define ZLG7290_ADDR_WRITE        0x70
#define ZLG7290_ADDR_READ         0x71

/* ??????? */
#define Key                       0x01    // ?????
#define DisplayBuf0               0x10    // ?????????

/*  
#define SEG_A   0x01
#define SEG_B   0x02
#define SEG_C   0x04
#define SEG_D   0x08
#define SEG_E   0x10
#define SEG_F   0x20
#define SEG_G   0x40
#define SEG_DP  0x80
*/
/*
#define DIGIT_0     (SEG_A | SEG_B | SEG_C | SEG_D | SEG_E | SEG_F)
#define DIGIT_1     (SEG_B | SEG_C)
#define DIGIT_2     (SEG_A | SEG_B | SEG_D | SEG_E | SEG_G)
#define DIGIT_3     (SEG_A | SEG_B | SEG_C | SEG_D | SEG_G)
#define DIGIT_4     (SEG_B | SEG_C | SEG_F | SEG_G)
#define DIGIT_5     (SEG_A | SEG_C | SEG_D | SEG_F | SEG_G)
#define DIGIT_6     (SEG_A | SEG_C | SEG_D | SEG_E | SEG_F | SEG_G)
#define DIGIT_7     (SEG_A | SEG_B | SEG_C)
#define DIGIT_8     (SEG_A | SEG_B | SEG_C | SEG_D | SEG_E | SEG_F | SEG_G)
#define DIGIT_9     (SEG_A | SEG_B | SEG_C | SEG_D | SEG_F | SEG_G)
*/

/* ?????? - ?????? */
void I2C_ZLG7290_Read(I2C_HandleTypeDef *I2Cx, uint8_t I2C_Addr, uint8_t addr, uint8_t *buf, uint8_t num);
void I2C_ZLG7290_WriteOneByte(I2C_HandleTypeDef *I2Cx, uint8_t I2C_Addr, uint8_t addr, uint8_t value);
void I2C_ZLG7290_Write(I2C_HandleTypeDef *I2Cx, uint8_t I2C_Addr, uint8_t addr, uint8_t *buf, uint8_t num);

/* ?????? */
void ZLG7290_ClearDisplay(void);
void ZLG7290_DisplayString(uint8_t* str);
uint8_t ZLG7290_GetKey(void);

#endif /* __ZLG7290_H */






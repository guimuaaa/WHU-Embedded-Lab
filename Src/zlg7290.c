#include "zlg7290.h"

/* ?????? */
#define I2C_Open_FLAG_TIMEOUT     ((uint32_t)0x1000)
#define I2C_Open_LONG_TIMEOUT     ((uint32_t)0xffff)
__IO uint32_t  I2CTimeout = I2C_Open_LONG_TIMEOUT;

/* ???? hi2c1 */
extern I2C_HandleTypeDef hi2c1;

/*******************************************************************************
* Function Name  : I2C_ZLG7290_Read
* Description    : ??ZLG7290??
*******************************************************************************/
void I2C_ZLG7290_Read(I2C_HandleTypeDef *I2Cx, uint8_t I2C_Addr, uint8_t addr, uint8_t *buf, uint8_t num)
{
    while(HAL_I2C_Mem_Read(I2Cx, I2C_Addr, addr, I2C_MEMADD_SIZE_8BIT, buf, num, I2CTimeout) != HAL_OK)
    {
        /* ?????? */
    }
}

/*******************************************************************************
* Function Name  : I2C_ZLG7290_WriteOneByte
* Description    : ??????ZLG7290
*******************************************************************************/
void I2C_ZLG7290_WriteOneByte(I2C_HandleTypeDef *I2Cx, uint8_t I2C_Addr, uint8_t addr, uint8_t value)
{   
    while(HAL_I2C_Mem_Write(I2Cx, I2C_Addr, addr, I2C_MEMADD_SIZE_8BIT, &value, 1, I2CTimeout) != HAL_OK)
    {
        /* ?????? */
    }
}

/*******************************************************************************
* Function Name  : I2C_ZLG7290_Write
* Description    : ??????ZLG7290
*******************************************************************************/
void I2C_ZLG7290_Write(I2C_HandleTypeDef *I2Cx, uint8_t I2C_Addr, uint8_t addr, uint8_t *buf, uint8_t num)
{
    for(uint8_t i = 0; i < num; i++)
    {
        I2C_ZLG7290_WriteOneByte(I2Cx, I2C_Addr, addr + i, buf[i]);
        HAL_Delay(5);  // ??????
    }
}

/*******************************************************************************
* Function Name  : ZLG7290_ClearDisplay
* Description    : ???????
*******************************************************************************/
void ZLG7290_ClearDisplay(void)
{
    uint8_t clear_data[8] = {0};
    I2C_ZLG7290_Write(&hi2c1, ZLG7290_ADDR_WRITE, DisplayBuf0, clear_data, 8);
}

/*******************************************************************************
* Function Name  : ZLG7290_DisplayString
* Description    : ?????
*******************************************************************************/
void ZLG7290_DisplayString(uint8_t* str)
{
    I2C_ZLG7290_Write(&hi2c1, ZLG7290_ADDR_WRITE, DisplayBuf0, str, 8);
}

/*******************************************************************************
* Function Name  : ZLG7290_GetKey
* Description    : ?????
*******************************************************************************/
uint8_t ZLG7290_GetKey(void)
{
    uint8_t key_value = 0;
    I2C_ZLG7290_Read(&hi2c1, ZLG7290_ADDR_READ, Key, &key_value, 1);
    return key_value;
}

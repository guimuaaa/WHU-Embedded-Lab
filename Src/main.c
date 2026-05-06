/**
  ******************************************************************************
  * 文件名称          : main.c
  * 文件描述          : ZLG7290 密码锁系统
  * 说明：本文件为STM32F4系列微控制器上的密码锁系统主程序，集成了按键输入、密码验证、
  *       状态保存与恢复、看门狗、低功耗管理、显示控制等功能。
  ******************************************************************************
  */

/* 包含文件 ------------------------------------------------------------------*/
#include "stm32f4xx_hal.h"           // HAL库头文件
#include "i2c.h"                     // I2C驱动
#include "usart.h"                   // 串口驱动
#include "gpio.h"                    // GPIO驱动
#include "zlg7290.h"                 // ZLG7290芯片驱动
#include "stdio.h"                   // 标准输入输出
#include <string.h>                  // 字符串操作
#include "stm32f4xx_hal_iwdg.h"     // 独立看门狗
#include "stm32f4xx_hal_pwr.h"      // 电源管理

/* USER CODE BEGIN PV */
/* 用户定义宏和变量 */
#define BOOT_MAGIC_NUMBER         0x55AA1234  // 启动标志，用于区分冷启动和热启动
#define MAX_PASSWORD_LEN          6           // 密码最大长度
#define DEFAULT_PASSWORD          "123456"    // 默认密码
#define MAX_ERROR_COUNT           3           // 最大错误尝试次数
#define LOCK_TIME_MS              10000       // 锁定时间（毫秒）
#define INPUT_TIMEOUT_MS          40000       // 输入超时（毫秒）
#define UNLOCK_DISPLAY_MS         5000        // 解锁显示时间（毫秒）
#define DEBOUNCE_TIME_MS          50          // 按键消抖时间（毫秒）

/* 启动类型枚举 */
typedef enum {
    BOOT_COLD = 0,      // 冷启动 - 重新上电
    BOOT_WARM_WDT,      // 热启动 - 看门狗复位
    BOOT_WARM_SOFT,     // 热启动 - 软件复位
    BOOT_WARM_OTHER     // 热启动 - 其他复位
} BootType;

volatile BootType boot_type = BOOT_COLD; // 当前启动类型
uint32_t boot_counter = 0;               // 启动计数器

/* 系统备份状态结构体 */
typedef struct {
    uint8_t saved_error_count;           // 保存的错误计数
    uint8_t saved_is_locked;             // 保存的锁定状态
    uint32_t saved_lock_remain;      // 保存的锁定剩余时间
    uint8_t saved_state;                 // 保存的系统状态
    uint8_t saved_input_index;           // 保存的输入索引
    char saved_input_password[MAX_PASSWORD_LEN + 1]; // 保存的输入密码
} SystemBackupState;

SystemBackupState backup_state; // 备份状态实例
/* USER CODE END PV */

/* 数据加密密钥 */
#define DATA_KEY 0x5A5A1234

/* 看门狗配置 */
#define WATCHDOG_RELOAD_VALUE     0xFFF      // 重载值，约26.2秒（LSI=32kHz）
#define WATCHDOG_PRESCALER        IWDG_PRESCALER_256
#define WATCHDOG_FEED_INTERVAL    2000       // 喂狗间隔2秒

/* 看门狗句柄和变量 */
static IWDG_HandleTypeDef hiwdg;
static uint32_t last_feed_time = 0;

/* ZLG7290 I2C地址定义 */
#define ZLG_READ_ADDRESS          0x71       // 读取地址
#define ZLG_WRITE_ADDRESS         0x70       // 写入地址
#define ZLG_KEY_REG               0x01       // 按键寄存器
#define ZLG_DISPLAY_BUF           0x10       // 显示缓冲区地址

/* 按键映射定义 */
#define KEY_1                     0x1C
#define KEY_2                     0x1B
#define KEY_3                     0x1A
#define KEY_4                     0x14
#define KEY_5                     0x13
#define KEY_6                     0x12
#define KEY_7                     0x0C
#define KEY_8                     0x0B
#define KEY_9                     0x0A
#define KEY_STAR                  0x04       // 星号键
#define KEY_0                     0x03
#define KEY_HASH                  0x02       // 井号键
#define KEY_A                     0x19
#define KEY_B                     0x11
#define KEY_C                     0x09
#define KEY_D                     0x01

/* 音符频率定义 */
#define DO   262
#define RE   294
#define MI   330
#define FA   349
#define SO   392
#define LA   440
#define SI   494
#define DO_H 523

/* 音符结构体 */
typedef struct
{
    uint16_t freq;   // 频率
    uint16_t time;   // 持续时长（毫秒）
} Note;

/* 示例音乐：小星星 */
Note music[] =
{
    {DO, 500}, {DO, 500}, {SO, 500}, {SO, 500},
    {LA, 500}, {LA, 500}, {SO, 1000},

    {FA, 500}, {FA, 500}, {MI, 500}, {MI, 500},
    {RE, 500}, {RE, 500}, {DO, 1000},
};

/* 系统状态枚举 */
typedef enum {
    STATE_IDLE = 0,    // 空闲状态
    STATE_INPUT,       // 输入状态
    STATE_VERIFY,      // 验证状态
    STATE_CORRECT,     // 正确状态
    STATE_WRONG,       // 错误状态
    STATE_LOCKED       // 锁定状态
} SystemState;

/* 安全任务枚举 */
typedef enum { TASK_SAVE, TASK_LOG, TASK_DISPLAY, TASK_COUNT } SecurityTask;

/* 全局变量 */
volatile uint8_t key_interrupt_flag = 0;                // 按键中断标志
uint8_t display_buffer[8] = {0};                       // 显示缓冲区
char system_password[MAX_PASSWORD_LEN + 1] = DEFAULT_PASSWORD; // 系统密码
char input_password[MAX_PASSWORD_LEN + 1] = {0};       // 输入密码
uint8_t input_index = 0;                               // 输入索引
uint8_t error_count = 0;                               // 错误计数
uint32_t last_input_time = 0;                          // 最后输入时间
uint32_t lock_remain = LOCK_TIME_MS;                          // 锁定剩余时间
uint32_t unlock_display_time = 0;                      // 解锁显示时间
uint8_t is_locked = 0;                                 // 锁定标志
uint8_t is_unlocked = 0;                               // 解锁标志
SystemState current_state = STATE_IDLE;                // 当前系统状态

/* 函数声明 */
void SystemClock_Config(void);                         // 系统时钟配置

void MX_IWDG_Init(void);                               // 看门狗初始化
void Feed_Watchdog(void);                              // 喂狗
void Start_Watchdog(void);                             // 启动看门狗
void Check_Watchdog_Feed(void);                        // 检查并喂狗

void System_Init(void);                                // 系统初始化

void Process_Key(uint8_t key_value);                   // 按键处理
void Update_Display(void);                             // 更新显示
void Clear_Input(void);                                // 清除输入
void Verify_Password(void);                            // 验证密码
void Show_Message(const char* message);                // 显示消息
void Check_System_Status(void);                        // 检查系统状态
void Lock_System(void);                                // 锁定系统
void Unlock_System(void);                              // 解锁系统

void Display_Welcome(void);                            // 显示欢迎信息
void Display_Input(void);                              // 显示输入状态
void Display_Correct(void);                            // 显示正确状态
void Display_Wrong(void);                              // 显示错误状态
void Display_Locked(void);                             // 显示锁定状态

void Display_Timeout(void);                            // 显示超时状态
uint8_t Char_To_Segment(char ch);                      // 字符转段码
uint32_t Get_Current_Time(void);                       // 获取当前时间
void Key_Debounce(void);                               // 按键消抖
uint8_t Filter_Key_Input(uint8_t raw_key);          // 过滤按键输入

void delay_us(uint32_t us);                            // 微秒延时
void Beep_Play(uint16_t freq, uint32_t time_ms);       // 蜂鸣器播放
void Play_Music(Note *song, uint16_t len);             // 播放音乐

void LowPower_Delay(uint32_t Delay);                   // 低功耗延时
void Randomized_Delay(uint32_t base_ms, uint32_t range_ms); // 随机延时
uint32_t Get_Redundant_Data(void);                     // 获取冗余数据
void Refresh_Output_Content(void);                     // 刷新输出内容
void Refresh_Configurations(void);                     // 刷新配置

void Error_Handler(void);                              // 错误处理
void Detect_Boot_Type(void);                           // 检测启动类型
void Perform_Software_Reset(void);                     // 执行软件复位
void Save_System_State(void);                          // 保存系统状态
void Restore_System_State(void);                       // 恢复系统状态
void Update_Display_From_State(void);                  // 根据状态更新显示
/* USER CODE END PFP */

/**
  * @brief  主函数
  * @desc   系统入口点，完成初始化后进入主循环
  */
int main(void)
{
    /* MCU 初始化 */
    HAL_Init();                                        // 初始化HAL库
    __HAL_RCC_PWR_CLK_ENABLE();                        // 使能PWR时钟
    HAL_PWR_EnableBkUpAccess();                        // 允许访问备份域

    SystemClock_Config();                              // 配置系统时钟
    MX_GPIO_Init();                                    // 初始化GPIO
    MX_I2C1_Init();                                    // 初始化I2C1
    MX_USART1_UART_Init();                             // 初始化USART1
    
    /* 系统启动信息 */
    printf("\n\r\n\r=================================\r\n");
    printf("  ZLG7290 Password Lock System  \r\n");
    printf("=================================\r\n");
    
    /* 步骤1：检测启动类型 */
    Detect_Boot_Type();      // 1. 检测启动类型
    
    /* 根据启动类型进行相应处理 */
    if(boot_type == BOOT_COLD)
    {
        // 冷启动：添加延时
        printf("Cold boot: Adding 2 seconds delay...\r\n");
        HAL_Delay(2000);     // 延时2秒
    }
    else
    {
        // 热启动：静默恢复
        printf("Warm boot detected, silent recovery...\r\n");
    }
    
    /* 步骤2：系统初始化 */
    System_Init();           // 3. 系统初始化
    
    /* 步骤3：恢复系统状态（根据启动类型决定） */
    Restore_System_State();  // 4. 状态恢复
    
    printf("System ready. Password: %s\r\n", system_password);
    
    /* 主循环 */
    while (1)
    {
        /* 检查并喂狗 */
        Check_Watchdog_Feed();

        /* 检查系统状态 */
        Check_System_Status();

        /* 刷新配置 */
        Refresh_Configurations();
    
        /* 刷新输出内容 */
        Refresh_Output_Content();
        
        /* 处理按键中断 */
        if (key_interrupt_flag)
        {
            key_interrupt_flag = 0;                    // 清除中断标志
            
            /* 按键消抖 */
            Key_Debounce();
            
            /* 读取按键值 */
            uint8_t key_value = 0;
            I2C_ZLG7290_Read(&hi2c1, ZLG_READ_ADDRESS, ZLG_KEY_REG, &key_value, 1);
            
            if (key_value != 0x00 && key_value != 0xFF) // 有效按键
            {
                printf("Key pressed: 0x%02X\r\n", key_value);
                Process_Key(key_value);               // 处理按键

                /* 喂狗，防止因处理时间过长导致复位 */
                Feed_Watchdog();
            }
        }
        
        /* 更新显示 */
        Update_Display();
        
        HAL_Delay(10);                                // 延时10ms
    }
}

/**
  * @brief 保存系统状态
  * @desc  将当前系统状态保存到备份寄存器中
  */
void Save_System_State(void)
{
    /* 步骤1：打包核心状态数据（32位） */
    uint32_t raw_data = 0;
    
    // 错误计数（8位，0-255）
    raw_data |= ((uint32_t)error_count & 0xFF) << 24;
    
    // 锁定状态（1位）
    raw_data |= ((uint32_t)is_locked & 0x01) << 16;
    
    // 系统状态（8位）
    raw_data |= ((uint32_t)current_state & 0xFF) << 8;
    
    // 解锁状态（1位，放最低位）
    raw_data |= ((uint32_t)is_unlocked & 0x01);
    
    // 加密
    uint32_t encrypted = raw_data ^ DATA_KEY;
    
    /* 步骤2：保存到RAM备份结构体（用于调试） */
    backup_state.saved_error_count = error_count;
    backup_state.saved_is_locked = is_locked;
    backup_state.saved_lock_remain = lock_remain;
    backup_state.saved_state = current_state;
    backup_state.saved_input_index = input_index;
    
    // 保存输入密码
    strncpy(backup_state.saved_input_password, input_password, MAX_PASSWORD_LEN);
    backup_state.saved_input_password[MAX_PASSWORD_LEN] = '\0';
    
    /* 步骤3：保存到备份寄存器（冗余备份） */
    
    // 使能备份域访问
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
    
    // 冗余备份：写入三个寄存器
    RTC->BKP2R = encrypted;  // 备份寄存器2
    RTC->BKP5R = encrypted;  // 备份寄存器5  
    RTC->BKP6R = encrypted;  // 备份寄存器6
    
    /* 步骤4：保存锁定剩余时间（如有锁定） */
    if(is_locked) 
    {
        RTC->BKP3R = lock_remain ^ DATA_KEY;
    }
    else
    {
        RTC->BKP3R = 0;  // 未锁定
    }
    
    /* 步骤5：保存输入状态 */
    uint32_t input_state = 0;
    
    // 高4位：输入索引（0-6）
    input_state |= ((uint32_t)input_index & 0x0F) << 24;
       
    // 低24位：输入的前6个数字（每个4位）
    for(int i = 0; i < MAX_PASSWORD_LEN && i < input_index; i++)
    {
        if(input_password[i] >= '0' && input_password[i] <= '9')
        {
            uint8_t digit = input_password[i] - '0';
            input_state |= ((uint32_t)digit & 0x0F) << (i * 4);
        }
    }
    
    // 加密并保存到备份寄存器4
    RTC->BKP4R = input_state ^ DATA_KEY;
    
    /* 步骤6：保存解锁显示时间（如果已解锁） */
    if(is_unlocked)
    {
        RTC->BKP7R = unlock_display_time ^ DATA_KEY;
    }
    else
    {
        RTC->BKP7R = 0;
    }
    
    /* 步骤8：调试输出 */
    printf("[SAVE] State saved: ");
    printf("errors=%d, ", error_count);
    printf("locked=%d, ", is_locked);
    printf("state=%d, ", current_state);
    printf("input_idx=%d, ", input_index);
    printf("password=");
    
    for(int i = 0; i < input_index; i++) {
            printf("%c", input_password[i]);       
        }
    
    printf("\r\n");
    
    /* 步骤10：确保数据写入 */
    // 短暂延时，确保数据已写入寄存器
    for(volatile int i = 0; i < 100; i++);  // 空循环
}

/**
  * @brief 恢复系统状态
  * @desc  从备份寄存器恢复系统状态
  */
void Restore_System_State(void)
{
    uint32_t decrypted_data;
    
    switch(boot_type)
    {
        case BOOT_COLD: // 冷启动：重置所有状态
            printf("Cold boot: Resetting all states\r\n");
            error_count = 0;
            is_locked = 0;
            is_unlocked = 0;
            current_state = STATE_IDLE;
            input_index = 0;
            memset(input_password, 0, sizeof(input_password));
            
            // 显示欢迎信息
            Display_Welcome();
            break;
            
        case BOOT_WARM_WDT: 
        case BOOT_WARM_SOFT:
        case BOOT_WARM_OTHER: // 热启动：尝试恢复状态
        default: // 默认情况
            printf("Warm boot: Restoring all states...\r\n");
            
            // 1. 获取冗余备份数据
            decrypted_data = Get_Redundant_Data();
            
            // 2. 如果数据损坏，恢复安全状态
            if (decrypted_data == 0xFFFFFFFF) 
            {
                printf("Security Alert: Backup registers corrupted. Resetting to safe state.\r\n");
                error_count = 0;  // 重置为安全状态
                is_locked = 0;
                is_unlocked = 0;
                current_state = STATE_IDLE;
                input_index = 0;
                memset(input_password, 0, sizeof(input_password));
                Display_Welcome();  // 显示欢迎信息
                break;
            }

            // 3. 解析32位数据
            error_count = (decrypted_data >> 24) & 0xFF;
            is_locked = (decrypted_data >> 16) & 0x01;
            is_unlocked= decrypted_data &0x01;
            // 系统状态恢复
            current_state = (SystemState)((decrypted_data >> 8) & 0xFF);
            
            // 状态有效性检查
            if(current_state > 5){
                error_count=0;
                is_locked = 0;
                is_unlocked = 0;
                current_state = STATE_IDLE;
                input_index = 0;
                memset(input_password, 0, sizeof(input_password));
                Display_Welcome();  // 显示欢迎信息
                break;
            }
            
            // 4. 恢复锁定剩余时间（如有锁定）
            if(is_locked) 
            {
                lock_remain = RTC->BKP3R ^ DATA_KEY;
                current_state = STATE_LOCKED;
                Display_Locked();
                break;
            }

            // 5. 恢复输入状态
            uint32_t saved_input = RTC->BKP4R ^ DATA_KEY;
            input_index = (saved_input >> 24) & 0x0F;
            
            // 恢复输入密码
            memset(input_password, 0, sizeof(input_password));
            for(int i = 0; i < MAX_PASSWORD_LEN && i < input_index; i++)
            {
                uint8_t digit = (saved_input >> (i * 4)) & 0x0F;
                if(digit <= 9)
                {
                    input_password[i] = '0' + digit;
                }
            }
            
            printf("Full state restored: state=%d, input_index=%d, password=", 
                   current_state, input_index);
            for(int i = 0; i < input_index; i++) {
                printf("%c", input_password[i]);
            }
            printf("\r\n");
            
            // 根据恢复的状态更新显示
            Update_Display_From_State();
            break;
    }
}

/**
  * @brief  根据状态更新显示
  * @desc   根据当前系统状态更新显示内容
  */
void Update_Display_From_State(void)
{
    // 清空显示缓冲区
    memset(display_buffer, 0, sizeof(display_buffer));

    switch(current_state)
    {
        case STATE_IDLE:                               // 空闲状态
            Display_Welcome();
            break;
            
        case STATE_INPUT:                              // 输入状态
            Display_Input();
            break;
            
        case STATE_CORRECT:                            // 正确状态
            Display_Correct();
            break;
            
        case STATE_WRONG:                              // 错误状态
            Display_Wrong();
            break;
            
        case STATE_LOCKED:                             // 锁定状态
            Display_Locked();
            break;
        
        case STATE_VERIFY:                            // 验证状态（临时状态）
            Display_Input();                           // 保持输入显示
            break;
            
        default:                                       // 默认状态
            Display_Welcome();
            break;
    }
    // 写入显示缓冲区
    I2C_ZLG7290_Write(&hi2c1, ZLG_WRITE_ADDRESS, ZLG_DISPLAY_BUF, display_buffer, 8);
}

/**
  * @brief  检测启动类型
  * @desc   通过备份寄存器检测冷启动或热启动
  */
void Detect_Boot_Type(void)
{
    uint32_t backup_value;
    
    /* 使能PWR时钟和备份域访问 */
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    PWR->CR |= PWR_CR_DBP;
    
    /* 读取RTC备份寄存器0 */
    backup_value = RTC->BKP0R;
    
    if(backup_value == BOOT_MAGIC_NUMBER)
    {
        /* 热启动 */
        boot_type = BOOT_WARM_OTHER;
        
        uint32_t csr = RCC->CSR;                       // 读取控制状态寄存器
        
        if(csr & RCC_CSR_WDGRSTF)                      // 看门狗复位
        {
            boot_type = BOOT_WARM_WDT;
        }
        else if(csr & RCC_CSR_SFTRSTF)                 // 软件复位
        {
            boot_type = BOOT_WARM_SOFT;
        }
        
        /* 清除复位标志 */
        RCC->CSR |= RCC_CSR_RMVF;
    }
    else
    {
        /* 冷启动 */
        boot_type = BOOT_COLD;
    }
    
    /* 更新启动计数器和备份寄存器 */
    boot_counter = RTC->BKP1R;
    boot_counter++;
    RTC->BKP0R = BOOT_MAGIC_NUMBER;
    RTC->BKP1R = boot_counter;
    
    printf("Boot type: %d, Count: %lu\r\n", boot_type, boot_counter);
}

/**
  * @brief  执行软件复位
  * @desc   保存状态后执行系统复位
  */
void Perform_Software_Reset(void)
{
    printf(">> Saving state and performing software reset <<\r\n");
    
    /* 保存系统状态 */
    Save_System_State();
    
    /* 短暂延时确保数据保存 */
    HAL_Delay(50);
    
    /* 执行软件复位 */
    HAL_NVIC_SystemReset();
}

/**
  * @brief  看门狗初始化
  */
void MX_IWDG_Init(void)
{
    hiwdg.Instance = IWDG;
    hiwdg.Init.Prescaler = WATCHDOG_PRESCALER;
    hiwdg.Init.Reload = WATCHDOG_RELOAD_VALUE;
    
    /* 初始化看门狗 */
    if (HAL_IWDG_Init(&hiwdg) != HAL_OK)
    {
        Error_Handler();
    }
    printf("IWDG configured: Prescaler=%d, Reload=0x%04X\r\n", 
           WATCHDOG_PRESCALER, WATCHDOG_RELOAD_VALUE);
}

/**
  * @brief  启动看门狗
  */
void Start_Watchdog(void)
{
    if (HAL_IWDG_Start(&hiwdg) != HAL_OK)
    {
        Error_Handler();
    }
    printf("Watchdog started\r\n");
}

/**
  * @brief  喂狗
  */
void Feed_Watchdog(void)
{
    if (HAL_IWDG_Refresh(&hiwdg) != HAL_OK)
    {
        Error_Handler();
    }
    last_feed_time = HAL_GetTick();                   // 记录喂狗时间
}

/**
  * @brief  检查并喂狗
  * @desc   定期检查是否需要喂狗
  */
void Check_Watchdog_Feed(void)
{
    uint32_t current_time = HAL_GetTick();
    
    /* 如果超过喂狗间隔 */
    if (current_time - last_feed_time >= WATCHDOG_FEED_INTERVAL)
    {
        Feed_Watchdog();
    }
}

/**
  * @brief  系统初始化
  * @desc   初始化所有系统变量和硬件
  */
void System_Init(void)
{
    /* 初始化变量 */
    input_index = 0;
    error_count = 0;
    is_locked = 0;
    is_unlocked = 0;
    current_state = STATE_IDLE;
    memset(input_password, 0, sizeof(input_password));
    
    /* 初始化系统密码 */
    strncpy(system_password, DEFAULT_PASSWORD, MAX_PASSWORD_LEN);
    system_password[MAX_PASSWORD_LEN] = '\0';
    
    printf("Initial Password: %s\r\n", system_password);
    printf("Numbers Of Locked Errors: %d\r\n", MAX_ERROR_COUNT);
    printf("Locked Time: %d seconds\r\n", LOCK_TIME_MS/1000);
    
    /* 初始化看门狗 */
    MX_IWDG_Init();
    Start_Watchdog();
    Feed_Watchdog();                                  // 初始喂狗
    printf("WDG Initialized Successfully!\r\n");

    /* 清空显示 */
    uint8_t clear_data[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    HAL_I2C_Mem_Write(&hi2c1, 0x70 << 1, 0x10, I2C_MEMADD_SIZE_8BIT, clear_data, 8, 1000);
    
    /* 发送测试图案 */
    HAL_Delay(100);
    uint8_t test_pattern[8] = {0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02}; // 显示"-"
    HAL_I2C_Mem_Write(&hi2c1, 0x70 << 1, 0x10, I2C_MEMADD_SIZE_8BIT, test_pattern, 8, 1000);
    printf("Test pattern sent\r\n");
    HAL_Delay(1000);
}

/**
  * @brief  处理按键
  * @param  key_value 按键值
  */
void Process_Key(uint8_t key_value)
{
    char key_char = 0;                                // 按键字符
    static uint8_t reset_key_count = 0;               // 复位按键计数
    static uint32_t reset_key_time = 0;               // 复位按键时间
    uint32_t current_time = Get_Current_Time();
    
    /* 按键值映射 */
    switch(key_value)
    {
        case KEY_1:     key_char = '1'; break;
        case KEY_2:     key_char = '2'; break;
        case KEY_3:     key_char = '3'; break;
        case KEY_4:     key_char = '4'; break;
        case KEY_5:     key_char = '5'; break;
        case KEY_6:     key_char = '6'; break;
        case KEY_7:     key_char = '7'; break;
        case KEY_8:     key_char = '8'; break;
        case KEY_9:     key_char = '9'; break;
        case KEY_0:     key_char = '0'; break;
        case KEY_STAR:  key_char = '*'; break;
        case KEY_HASH:  key_char = '#'; break;
        default:        return;                       // 无效按键
    }
    
    /* 更新最后输入时间 */
    last_input_time = current_time;

    /* 根据当前状态处理按键 */
    switch (current_state)
    {
        case STATE_IDLE:                              // 空闲状态
        case STATE_INPUT:                             // 输入状态
            if (key_char >= '0' && key_char <= '9')   // 数字键
            {
                /* 输入数字 - 添加到密码 */
                if (input_index < MAX_PASSWORD_LEN)
                {
                    input_password[input_index] = key_char;
                    input_index++;
                    current_state = STATE_INPUT;
                    
                    /* 更新显示 */
                    Display_Input();
                    Save_System_State();
                    printf("saved status\n");
                }
                else
                {
                    printf("Password Full!\r\n");
                }
            }
            else if (key_char == '#')                 // 确认键
            {
                /* 确认键 - 开始验证 */
                if (input_index >= 4)                 // 至少4位
                {
                    input_password[input_index] = '\0';
                    printf("Input Password: %s\r\n", input_password);
                    current_state = STATE_VERIFY;
                    Verify_Password();
                }
                else
                {
                    printf("Password too short! At least 4 digits required.\r\n");
                    Show_Message("SHORT---");
                }
            }
            else if (key_char == '*')                 // 删除键
            {
                /* 删除键 - 删除最后一位 */
                if (input_index > 0)
                {
                    input_index--;                    // 索引减1
                    input_password[input_index] = '\0'; // 清空该位置
                    current_state = STATE_INPUT;      // 保持输入状态
                    Save_System_State();
                    printf("Last character deleted\r\n");
                    
                    /* 更新显示 */
                    if (input_index == 0)
                    {
                        // 全部删除，回到空闲状态
                        current_state = STATE_IDLE;
                        Display_Welcome();
                        printf("All input cleared, return to idle state\r\n");
                    }
                    else
                    {
                        // 还有输入，显示剩余
                        Display_Input();
                        printf("Remaining input: %s\r\n", input_password);
                    }
                }
                else
                {
                    printf("No input to delete\r\n");
                }
            }
            break;
            
        case STATE_CORRECT:                           // 正确状态
            /* 正确状态，按#返回 */
            if (key_char == '#')
            {
                current_state = STATE_IDLE;
                Clear_Input();
                Display_Welcome();
                printf("Return to idle state\r\n");
            }
            break;
            
        case STATE_WRONG:                             // 错误状态
            /* 错误状态，按#重新输入 */
            if (key_char == '#')
            {
                current_state = STATE_IDLE;
                Clear_Input();
                Display_Welcome();
                printf("Please re-enter the password\r\n");
            }
            break;
            
        default:
            break;
    }
    
    /* 检测复位组合键 (*##) */
    if(key_value == KEY_STAR)
    {
        reset_key_count = 1;
        reset_key_time = current_time;
    }
    else if(key_value == KEY_HASH && reset_key_count == 1)
    {
        reset_key_count = 2;
    }
    else if(key_value == KEY_HASH && reset_key_count == 2)
    {
        if(current_time - reset_key_time < 2000)      // 2秒内完成*##
        {
            printf("Reset sequence *## detected\r\n");
            Show_Message("RESET---");
            HAL_Delay(1000);
            Perform_Software_Reset();
        }
        reset_key_count = 0;
    }
    
    /* 超时重置复位检测 */
    if(current_time - reset_key_time > 2000)
    {
        reset_key_count = 0;
    }
}

/**
  * @brief  验证密码（带抗分析）
  * @desc   通过多种方式和随机延时增强密码验证的抗分析能力
  */
void Verify_Password(void)
{
    printf("Verifying password...\r\n");
    printf("System Password: %s\r\n", system_password);
    printf("Input Password: %s\r\n", input_password);
    
    /* 喂狗，防止验证过程超时 */
    Feed_Watchdog();
    
    /* 验证顺序检查 */
    uint8_t sequence_check = 0;
    
    /* 随机决定执行顺序 */
    uint8_t execution_order = HAL_GetTick() % 6; // 0-5，6种可能顺序
    
    uint8_t is_correct = 0;
    uint8_t steps_done = 0; // 记录已完成的步骤
    
    /* 执行验证步骤（可能乱序） */
    for(int attempt = 0; attempt < 4; attempt++) {
        uint8_t step_to_do = (execution_order + attempt) % 4;
        
        switch(step_to_do) {
            case 0: // 步骤1：密码比较
                if(!(steps_done & 0x01)) {
                    /* 随机选择比较算法 */
                    uint8_t algorithm_choice = HAL_GetTick() % 4;
                    
                    switch(algorithm_choice) {
                        case 0:
                            is_correct = (strcmp(input_password, system_password) == 0);
                            break;
                        case 1:
                            is_correct = 1;
                            for(int i = 0; i < MAX_PASSWORD_LEN; i++) {
                                if(input_password[i] != system_password[i]) {
                                    is_correct = 0;
                                    break;
                                }
                            }
                            if(is_correct) {
                                is_correct = (input_password[MAX_PASSWORD_LEN] == '\0');
                            }
                            break;
                        case 2:
                            is_correct = 1;
                            for(int i = MAX_PASSWORD_LEN-1; i >= 0; i--) {
                                if(input_password[i] != system_password[i]) {
                                    is_correct = 0;
                                    break;
                                }
                            }
                            break;
                        case 3:
                            {
                                uint8_t xor_sum = 0;
                                for(int i = 0; i < MAX_PASSWORD_LEN; i++) {
                                    xor_sum |= (input_password[i] ^ system_password[i]);
                                }
                                is_correct = (xor_sum == 0);
                                if(is_correct) {
                                    is_correct = (input_password[0] != '\0');
                                }
                            }
                            break;
                    }
                    steps_done |= 0x01; // 标记步骤1完成
                }
                break;
                
            case 1: // 步骤2：随机延时
                if(!(steps_done & 0x02)) {
                    Randomized_Delay(100, 500);
                    sequence_check += 10;
                    steps_done |= 0x02; // 标记步骤2完成
                }
                break;
                
            case 2: // 步骤3：模拟其他计算
                if(!(steps_done & 0x04)) {
                    // 这里可以添加一些无实际效果的运算
                    // 例如：计算一些临时值但不使用
                    steps_done |= 0x04; // 标记步骤3完成
                }
                break;
                
            case 3: // 步骤4：喂狗
                if(!(steps_done & 0x08)) {
                    // 确保看门狗不会超时
                    steps_done |= 0x08; // 标记步骤4完成
                }
                break;
        }
        
        // 在步骤之间添加微小随机延时
        if(attempt < 3) {
            uint32_t tiny_delay = 10 + (HAL_GetTick() % 40);
            LowPower_Delay(tiny_delay);
        }
    }
    
    /* 根据验证结果处理 */
    
    if (is_correct) // 密码正确
    {
        /* 验证顺序完整性 */
        if (sequence_check != 10) {
            Error_Handler();
        }
        // 1. 清除输入相关的备份寄存器
        RTC->BKP2R = 0;
        RTC->BKP3R = 0;
        RTC->BKP4R = 0;
        RTC->BKP5R = 0;
        RTC->BKP6R = 0;
        RTC->BKP7R = 0;

        // 2. 清 RAM 中的输入
        input_index = 0;
        memset(input_password, 0, sizeof(input_password));

        current_state = STATE_CORRECT;
        error_count = 0;
        is_unlocked = 1;
        unlock_display_time = Get_Current_Time();
        
        Display_Correct();
        Play_Music(music, sizeof(music) / sizeof(Note));
        HAL_Delay(2000);
        printf(">>> Password Correct! System Unlocked <<<\r\n");

        Feed_Watchdog();
    }
    else // 密码错误
    {
        if (sequence_check != 10) Perform_Software_Reset();
        
        current_state = STATE_WRONG;
        error_count++;
        
        Display_Wrong();
        printf(">>> Password Wrong! (Error %d/%d) <<<\r\n", error_count, MAX_ERROR_COUNT);
        
        if (error_count >= MAX_ERROR_COUNT)
        {
            Lock_System();
        }
    }
    
    input_index = 0;
    memset(input_password, 0, sizeof(input_password));
}

/**
  * @brief  清除输入
  */
void Clear_Input(void)
{
    input_index = 0;
    memset(input_password, 0, sizeof(input_password));
    current_state = STATE_IDLE;
    Display_Welcome();
}

/**
  * @brief  锁定系统
  */
void Lock_System(void)
{
    is_locked = 1;
    lock_remain = LOCK_TIME_MS;
    current_state = STATE_LOCKED;
    
    Display_Locked();
    printf(">>> Too many errors! System locked for %d seconds <<<\r\n", LOCK_TIME_MS/1000);

    /* 保存状态，以便复位/断电后恢复 */
    Save_System_State();

    /* 短暂延时，确保显示 */
    HAL_Delay(2000);
}

/**
  * @brief  解锁系统
  */
void Unlock_System(void)
{
    is_locked = 0;
    lock_remain = 0;
    error_count = 0;
    current_state = STATE_IDLE;
    Save_System_State();   // 清空备份
    printf(">>> Lock released. Can input password <<<\r\n");
    Display_Welcome();
}

/**
  * @brief  检查系统状态
  */
void Check_System_Status(void)
{
    static SystemState last_state = STATE_IDLE;       // 上次状态
    uint32_t current_time = Get_Current_Time();
    
    static uint32_t last_check_time = 0;
    static uint32_t last_lock_save = 0;
    
    /* 初始化时间基准 */
    if (last_check_time == 0)
    {
        last_check_time = current_time;
        return;
    }
    
    /* 状态变化检测 */
    if(current_state != last_state)
    {
        printf("State changed from %d to %d\r\n", last_state, current_state);
        Save_System_State();
        last_state = current_state;
    }
    
    uint32_t delta = current_time - last_check_time;
    last_check_time = current_time;
    
    /* 锁定状态处理 */
    if (is_locked)
    {
        if (lock_remain > delta)
            lock_remain -= delta;
        else
            lock_remain = 0;
        // 每 1 秒保存一次剩余时间
        if (current_time - last_lock_save >= 1000)
        {
            Save_System_State();
            last_lock_save = current_time;
        }
        if (lock_remain == 0)
        {
            Unlock_System();
        }

        return;
    }
    
    /* 解锁显示超时处理 */
    if (is_unlocked && (current_state == STATE_CORRECT))
    {
        if (current_time - unlock_display_time >= UNLOCK_DISPLAY_MS) // 解锁显示超时
        {
            current_state = STATE_IDLE;
            is_unlocked = 0;
            Display_Welcome();
            printf("Return to idle state\r\n");
        }
    }
    
    /* 输入超时处理 */
    if ((current_state == STATE_INPUT) && (input_index > 0))
    {
        if (current_time - last_input_time >= INPUT_TIMEOUT_MS) // 输入超时
        {
            printf(">>> Input timeout <<<\r\n");
            Clear_Input();
            Display_Timeout();
        }
    }
}

/**
  * @brief  显示欢迎信息
  */
void Display_Welcome(void)
{
    Show_Message("PASS----");
}

/**
  * @brief  显示输入状态
  */
void Display_Input(void)
{
    /* 清空显示缓冲区 */
    memset(display_buffer, 0, sizeof(display_buffer));
    
    /* 显示输入的点 */
    for (uint8_t i = 0; i < input_index && i < 8; i++)
    {
        display_buffer[i] = 0x80;                     // 小数点
    }
    
    I2C_ZLG7290_Write(&hi2c1, ZLG_WRITE_ADDRESS, ZLG_DISPLAY_BUF, display_buffer, 8);
}

/**
  * @brief  显示正确状态
  */
void Display_Correct(void)
{
    Show_Message("OPEN----");
}

/**
  * @brief  显示错误状态
  */
void Display_Wrong(void)
{
    Show_Message("ERR-----");
}

/**
  * @brief  显示锁定状态
  */
void Display_Locked(void)
{
    Show_Message("LOC-----");
}

/**
  * @brief  显示超时状态
  */
void Display_Timeout(void)
{
    Show_Message("TOUT---");
}

/**
  * @brief  显示消息
  * @param  message 要显示的消息字符串
  */
void Show_Message(const char* message)
{
    uint8_t temp_buffer[8] = {0};
    uint8_t len = strlen(message);
    
    if (len > 8) len = 8;                            // 最多显示8个字符
    
    for (uint8_t i = 0; i < len; i++)
    {
        temp_buffer[i] = Char_To_Segment(message[i]); // 转换字符为段码
    }
    
    I2C_ZLG7290_Write(&hi2c1, ZLG_WRITE_ADDRESS, ZLG_DISPLAY_BUF, temp_buffer, 8);
}

/**
  * @brief  更新显示
  */
void Update_Display(void)
{
    /* 状态特殊显示处理 */
    switch (current_state)
    {
        case STATE_LOCKED:
            /* 锁定状态闪烁显示 */
            if ((Get_Current_Time() / 500) % 2)       // 每500ms切换
            {
                Display_Locked();
            }
            else
            {
                memset(display_buffer, 0, sizeof(display_buffer));
                I2C_ZLG7290_Write(&hi2c1, ZLG_WRITE_ADDRESS, ZLG_DISPLAY_BUF, display_buffer, 8);
            }
            break;
            
        default:
            break;
    }
}

/**
  * @brief  字符转段码
  * @param  ch 字符
  * @return 段码值
  */
uint8_t Char_To_Segment(char ch)
{
    switch (ch)
    {
        case 'A': return (0xEE);  // A
        case 'C': return (0x9C);  // C
        case 'E': return (0x9E);  // E
        case 'H': return (0x6E);  // H
        case 'L': return (0x1C);  // L
        case 'N': return (0xEC);  // N
        case 'O': return (0xFC);  // O
        case 'P': return (0xCE);  // P
        case 'R': return (0xEE);  // R
        case 'S': return (0xB6);  // S
        case 'T': return (0xE0);  // T
        case 'U': return (0x7C);  // U
        case '-': return (0x02);  // -
        case '_': return (0x10);  // _
        case ' ': return (0x00);  // 空格
        default:  return (0x00);  // 默认
    }
}

/**
  * @brief  获取当前时间
  * @return 当前tick数（毫秒）
  */
uint32_t Get_Current_Time(void)
{
    return HAL_GetTick();
}

/**
  * @brief  按键消抖
  */
void Key_Debounce(void)
{
    static uint32_t last_key_time = 0;                // 上次按键时间
    uint32_t current_time = HAL_GetTick();
    
    if (current_time - last_key_time < DEBOUNCE_TIME_MS) // 消抖时间内
    {
        /* 认为是抖动，忽略 */
        return;
    }
    
    last_key_time = current_time;                     // 更新按键时间
}
uint8_t Filter_Key_Input(uint8_t raw_key) {
    uint32_t current_time = HAL_GetTick();

    // 1. 基础过滤：排除 ZLG7290 在无按键时的 0x00 或 0xFF
    if (raw_key == 0x00 || raw_key == 0xFF) {
        last_stable_key = 0;
        return 0;
    }

    // 2. 机械去抖：必须维持稳定的电平一段时间
    // 如果当前键值与上次不同，记录时间，暂不处理
    static uint8_t pending_key = 0;
    static uint32_t first_detection_time = 0;

    if (raw_key != pending_key) {
        pending_key = raw_key;
        first_detection_time = current_time;
        return 0; // 抖动期间，返回无效
    } 

    // 3. 确认稳定：只有持续稳定 DEBOUNCE_TIME_MS 以上才认为有效
    if ((current_time - first_detection_time) < DEBOUNCE_TIME_MS) {
        return 0; 
    }

    // 4. 连击抑制：防止长按按键导致连续输入
    // 只有当按键释放过，或者距离上次有效触发超过一定时间（如 300ms）才允许下一次
    if (raw_key == last_stable_key && (current_time - last_valid_key_time < 300)) {
        return 0;
    }

    // 5. 校验合法性：确保键值在定义的范围内（0-9, *, #）
    // 这一步防止 I2C 总线受到电磁干扰产生的随机错误字节
    switch(raw_key) {
        case KEY_0: case KEY_1: case KEY_2: case KEY_3:
        case KEY_4: case KEY_5: case KEY_6: case KEY_7:
        case KEY_8: case KEY_9: case KEY_STAR: case KEY_HASH:
            last_stable_key = raw_key;
            last_valid_key_time = current_time;
            return raw_key; // 通过所有滤波，返回有效键值
        default:
            return 0; // 干扰产生的非法键值
    }
}
/**
  * @brief  微秒延时（基于168MHz系统时钟）
  * @param  us 微秒数
  */
void delay_us(uint32_t us) {
    uint32_t count = us * (SystemCoreClock / 1000000) / 5; // 计算循环次数
    while(count--);
}

/**
  * @brief  蜂鸣器播放
  * @param  freq 频率（Hz）
  * @param  time_ms 持续时间（毫秒）
  */
void Beep_Play(uint16_t freq, uint32_t time_ms)
{
    uint32_t i;
    if (freq == 0)                                    // 频率为0则不发声
    {
        HAL_Delay(time_ms);                           // 仅延时
        return;
    }

    uint32_t half_period_us = 1000000 / (freq * 2);   // 半周期（微秒）
    uint32_t total_cycles = (time_ms * 1000) / (half_period_us * 2); // 总周期数
    
    for (i = 0; i < total_cycles; i++)
    {
        HAL_GPIO_WritePin(GPIOG, GPIO_PIN_6, GPIO_PIN_SET);   // 输出高电平
        delay_us(half_period_us);

        HAL_GPIO_WritePin(GPIOG, GPIO_PIN_6, GPIO_PIN_RESET); // 输出低电平
        delay_us(half_period_us);
    }
}

/**
  * @brief  播放音乐
  * @param  song 音符数组
  * @param  len 数组长度
  */
void Play_Music(Note *song, uint16_t len)
{
    uint16_t i;
    for (i = 0; i < len; i++)
    {
        Beep_Play(song[i].freq, song[i].time);        // 播放每个音符
        HAL_Delay(50);                                // 音符间隔
        Feed_Watchdog();                              // 防止超时
    }
}

/**
  * @brief  低功耗延时
  * @param  ms 毫秒数
  */
void LowPower_Delay(uint32_t ms)
{
    uint32_t start = HAL_GetTick();
    
    /* 使能PWR时钟 */
    __HAL_RCC_PWR_CLK_ENABLE(); 

    while((HAL_GetTick() - start) < ms)
    {
        /* 1. 喂狗 */
        Feed_Watchdog(); 

        /* 2. 进入睡眠模式：CPU停止，仅SysTick(1ms)中断唤醒 */
        HAL_PWR_EnterSLEEPMode(PWR_MAINREGULATOR_ON, PWR_SLEEPENTRY_WFI);
    }
}

/**
  * @brief  随机延时
  * @param  base_ms 基础时长（毫秒）
  * @param  range_ms 随机范围（毫秒）
  */
void Randomized_Delay(uint32_t base_ms, uint32_t range_ms) {
    // 延时 base_ms + (0 到 range_ms 之间) 的随机时间
    uint32_t random_offset = (HAL_GetTick() % range_ms); 
    LowPower_Delay(base_ms + random_offset);
}

/**
  * @brief  获取冗余数据
  * @return 解密后的数据
  */
uint32_t Get_Redundant_Data(void)
{
    uint32_t b2 = RTC->BKP2R;
    uint32_t b5 = RTC->BKP5R;
    uint32_t b6 = RTC->BKP6R;

    /* 多数表决：三个寄存器中至少两个相同，则取相同值 */
    if (b2 == b5) return b2 ^ DATA_KEY;
    if (b2 == b6) return b2 ^ DATA_KEY;
    if (b5 == b6) return b5 ^ DATA_KEY;

    /* 全部不同，数据损坏 */
    printf("CRITICAL ERROR: All redundant backups corrupted!\r\n");
    return 0xFFFFFFFF; 
}

/**
  * @brief  错误处理
  */
void Error_Handler(void)
{
    /* 此处可以添加错误处理代码，如记录日志等 */
    printf("Error_Handler called!\r\n");
    
    /* 显示错误信息 */
    Show_Message("ERR-----");
    
    /* 进入死循环，等待复位 */
    while (1)
    {
        // 可以添加LED闪烁等指示
    }
}

/**
  * @brief  GPIO外部中断回调
  * @param  GPIO_Pin 触发中断的GPIO引脚
  */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == GPIO_PIN_13)                     // 按键中断引脚
    {
        key_interrupt_flag = 1;                      // 设置按键中断标志
    }
}

/**
  * @brief  UART重定向
  * @param  ch 要发送的字符
  * @param  f 文件指针
  * @return 发送的字符
  */
int fputc(int ch, FILE *f)
{
    uint8_t temp[1] = {(uint8_t)ch};
    HAL_UART_Transmit(&huart1, temp, 1, 10);         // 通过UART发送字符
    return ch;
}

/* USER CODE BEGIN PFP */
void Refresh_Configurations(void);  // 刷新配置函数声明
/* USER CODE END PFP */

/* USER CODE BEGIN 0 */
/**
  * @brief 刷新配置
  * @desc 定期刷新系统配置，防止硬件状态异常
  */
void Refresh_Configurations(void)
{
    static uint32_t last_refresh_time = 0;
    uint32_t current_time = HAL_GetTick();
    
    // 每10秒刷新一次
    if (current_time - last_refresh_time >= 100000)
    {
        printf("Refreshing configurations...\r\n");
        
        // 重新初始化I2C（可选，需谨慎）
        // HAL_I2C_DeInit(&hi2c1);
        // MX_I2C1_Init();
        
        // 重置GPIO状态（如蜂鸣器引脚）
        HAL_GPIO_WritePin(GPIOG, GPIO_PIN_6, GPIO_PIN_RESET); // 关闭蜂鸣器
        
        // 喂狗，重置看门狗计时
        Feed_Watchdog();
        
        // 刷新显示（防止显示异常）
        Update_Display();
        
        last_refresh_time = current_time;
        printf("Configurations refreshed at %lums\r\n", current_time);
    }
}
/* USER CODE END 0 */

/* USER CODE BEGIN PFP */
/* USER CODE END PFP */

/* USER CODE BEGIN 0 */
/**
  * @brief 刷新输出内容
  * @desc 定期检查并刷新显示内容，防止显示异常
  */
void Refresh_Output_Content(void)
{
    static uint32_t last_display_refresh = 0;
    uint32_t current_time = HAL_GetTick();
    
    // 每5秒检查一次显示内容
    if (current_time - last_display_refresh >= 5000)
    {
        // 读取当前显示缓冲区内容
        uint8_t temp_buffer[8];
        I2C_ZLG7290_Read(&hi2c1, ZLG_READ_ADDRESS, ZLG_DISPLAY_BUF, temp_buffer, 8);
        
        // 比较实际显示内容与期望内容
        uint8_t mismatch = 0;
        for (int i = 0; i < 8; i++)
        {
            if (temp_buffer[i] != display_buffer[i])
            {
                mismatch = 1;
                break;
            }
        }
        
        if (mismatch)
        {
            printf("Display mismatch detected! Refreshing...\r\n");
            // 重新写入显示内容
            Update_Display_From_State();
        }
        
        last_display_refresh = current_time;
    }
}
/* USER CODE END 0 */

/**
  * @brief  系统时钟配置
  */
void SystemClock_Config(void)
{
    RCC_OscInitTypeDef RCC_OscInitStruct;
    RCC_ClkInitTypeDef RCC_ClkInitStruct;
    
    __PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
    
    RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    RCC_OscInitStruct.HSEState = RCC_HSE_ON;
    RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
    RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    RCC_OscInitStruct.PLL.PLLM = 25;
    RCC_OscInitStruct.PLL.PLLN = 336;
    RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
    RCC_OscInitStruct.PLL.PLLQ = 4;
    HAL_RCC_OscConfig(&RCC_OscInitStruct);
    
    RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_SYSCLK|RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
    RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;
    HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5);
    
    HAL_SYSTICK_Config(HAL_RCC_GetHCLKFreq() / 1000); // 配置SysTick为1ms中断
    HAL_SYSTICK_CLKSourceConfig(SYSTICK_CLKSOURCE_HCLK);
    HAL_NVIC_SetPriority(SysTick_IRQn, 0, 0);
}

#ifdef USE_FULL_ASSERT
/**
  * @brief  断言失败处理
  */
void assert_failed(uint8_t* file, uint32_t line)
{
    /* 用户可在此处添加断言失败处理代码 */
}
#endif

/**
  * @}
  */

/**
  * @}
  */

/************************ (C) COPYRIGHT STMicroelectronics *****END OF FILE****/
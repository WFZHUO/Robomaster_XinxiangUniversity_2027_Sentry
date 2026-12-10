/**
 * @file tsk_config_and_callback.cpp
 * @author WangFongzhuo
 * @brief 当成main.c来用
 * @version 1.0
 * @date 2026-04-18
 */

/* Includes ------------------------------------------------------------------*/

#include "tsk_config_and_callback.h"
#include "drv_tim.h"
#include "drv_uart.h"
#include "drv_usb.h"
#include "drv_can.h"
#include "drv_spi.h"
#include "drv_ospi.h"
#include "sys_timestamp.h"
#include "alg_waveform.h"
#include "bsp_ws2812.h"
#include "bsp_buzzer.h"
#include "bsp_BuzzerSongs.h"
#include "bsp_arkey.h"
#include "bsp_w25q64jv.h"
#include "dvc_serialplot.h"
#include "ita_robot.h"
#include "bsp_power.h"
#include "dvc_motor_dm.h"
#include "bsp_bmi088.h"

/* Macros --------------------------------------------------------------------*/

//---

/* Types ---------------------------------------------------------------------*/

//---

/* Variables -----------------------------------------------------------------*/

// 板载Key
Class_ArkKey Key;

// Serialplot
Class_Serialplot_UART Serialplot;
const char *Serialplot_Rx_List[] =
{
    "op",
    "oi",
    "od",
    "ap",
    "ai",
    "ad",
    "fre",
};
// Serialplot测试用变量
float Chassis_Target_Velocity_X = 0.0f, Chassis_Target_Velocity_Y = 0.0f, Chassis_Target_Omega = 0.0f;
float Chassis_Now_Velocity_X = 0.0f, Chassis_Now_Velocity_Y = 0.0f, Chassis_Now_Omega = 0.0f;
float Chassis_Target_Wheel_Omega[4] = {};
float Chassis_Now_Wheel_Omega[4] = {};
float DR16_Left_X = 0.0f, DR16_Left_Y = 0.0f, DR16_Right_X = 0.0f;
float DM_Encoder = 0.0f;
float DM_Now_Angle = 0.0f;
float DM_Now_Omega = 0.0f;
float DM_Now_Current = 0.0f;
float DM_MOS_Temperature = 0.0f;
float DM_Rotor_Temperature = 0.0f;
float DM_Target_Omega = 0.0f;
float DM_Target_Current = 0.0f;
float DM_2_Target_Omega = 0.0f;
float DM_2_Now_Omega = 0.0f;

// 波形发生器
Class_Waveform Waveform;
float Waveform_Out;

// 机器人
Class_Robot Robot;

// 达妙电机测试
Class_Motor_DM_4310_V1_1_V2 Motor_DM;
Class_Motor_DM_4310_V1_2_V4 Motor_DM_2;

// 全局初始化完成标志位
bool init_finished = false;

/* Function prototypes -------------------------------------------------------*/

//---

/* Function definitions ------------------------------------------------------*/

/**
 * @brief UART10任务回调函数
 */
void UART10_Callback(uint8_t *Buffer, uint16_t Length)
{
    Serialplot.UART_RxCpltCallback(Buffer, static_cast<uint16_t>(Length));

    switch (Serialplot.Get_Variable_Index())
    {
        case 0: 
            Motor_DM.PID_Omega.Set_K_P(Serialplot.Get_Variable_Value());
            Motor_DM_2.PID_Omega.Set_K_P(Serialplot.Get_Variable_Value());
            break;

        case 1:
            Motor_DM.PID_Omega.Set_K_I(Serialplot.Get_Variable_Value());
            Motor_DM_2.PID_Omega.Set_K_I(Serialplot.Get_Variable_Value());
            break;

        case 2:
            Motor_DM.PID_Omega.Set_K_D(Serialplot.Get_Variable_Value());
            Motor_DM_2.PID_Omega.Set_K_D(Serialplot.Get_Variable_Value());
            break;

        case 3: 
            Motor_DM.PID_Angle.Set_K_P(Serialplot.Get_Variable_Value());
            Motor_DM_2.PID_Angle.Set_K_P(Serialplot.Get_Variable_Value());
            break;

        case 4: 
            Motor_DM.PID_Angle.Set_K_I(Serialplot.Get_Variable_Value());
            Motor_DM_2.PID_Angle.Set_K_I(Serialplot.Get_Variable_Value());
            break;

        case 5:
            Motor_DM.PID_Angle.Set_K_D(Serialplot.Get_Variable_Value());
            Motor_DM_2.PID_Angle.Set_K_D(Serialplot.Get_Variable_Value());
            break;

        case 6:
            // 预留变量, 暂时没有功能
            break;

        default:
            break;
    }
}

/**
 * @brief UART5任务回调函数
 */
void UART5_Callback(uint8_t *Buffer, uint16_t Length)
{
    Robot.DR16.UART_RxCpltCallback(Buffer, Length);
}

/**
 * @brief USB任务回调函数
 */
void USB0_Callback(uint8_t *Buffer, uint32_t Length)
{
}

/**
 * @brief CAN1任务回调函数
 *
 * @param Header 接收帧头
 * @param Buffer 接收数据缓冲区
 */
void CAN1_Callback(FDCAN_RxHeaderTypeDef &Header, uint8_t *Buffer)
{
    Robot.Chassis.CAN_RxCpltCallback(Header.Identifier, Buffer);
    
    if (Header.Identifier == Motor_DM.Get_CAN_Rx_ID())
    {
        Motor_DM.CAN_RxCpltCallback(Buffer);
        
    }
    if (Header.Identifier == Motor_DM_2.Get_CAN_Rx_ID())
    {
        Motor_DM_2.CAN_RxCpltCallback(Buffer);
    }
}

/**
 * @brief OSPI1任务回调函数
 *
 * @param Operation 完成或发生错误的操作类型
 * @param Buffer 数据缓冲区, 无数据或发生错误时为nullptr
 * @param Length 有效数据长度
 * @param Error_Code HAL错误码, 正常回调时均为HAL_OSPI_ERROR_NONE, 进入HAL_OSPI_ErrorCallback时为对应错误码
 */
void OSPI1_Callback(enum Enum_OSPI_Operation Operation, uint8_t *Buffer, uint32_t Length, uint32_t Error_Code)
{
    BSP_W25Q64JV.OSPI_Callback(Operation, Buffer, Length, Error_Code);
}

/**
 * @brief 1ms定时器回调函数
 */
void Task1ms_Callback()
{
    // 1ms任务

    // 按键状态更新
    if(Key.isPressed)
    {
    }
    Class_ArkKey::ClearAllFlags();
    
    // 更新波形
    Waveform_Out = Waveform.Update();

    Robot.TIM_1ms_Calculate_Callback();
    Robot.CAN_Transmit();

    Motor_DM.Set_Target_Omega(Waveform_Out);
    Motor_DM_2.Set_Target_Omega(Waveform_Out);
    Motor_DM.TIM_Calculate_PeriodElapsedCallback();
    Motor_DM_2.TIM_Calculate_PeriodElapsedCallback();
    Motor_DM_CAN_Transmit(&hfdcan1, Motor_DM.Get_CAN_Tx_ID());

    // Serialplot
    DR16_Left_X = Robot.DR16.Get_Left_X();
    DR16_Left_Y = Robot.DR16.Get_Left_Y();
    DR16_Right_X = Robot.DR16.Get_Right_X();
    Chassis_Target_Velocity_X = Robot.Chassis.Get_Target_Velocity_X();
    Chassis_Target_Velocity_Y = Robot.Chassis.Get_Target_Velocity_Y();
    Chassis_Target_Omega = Robot.Chassis.Get_Target_Omega();
    Chassis_Now_Velocity_X = Robot.Chassis.Get_Now_Velocity_X();
    Chassis_Now_Velocity_Y = Robot.Chassis.Get_Now_Velocity_Y();
    Chassis_Now_Omega = Robot.Chassis.Get_Now_Omega();
    for(uint8_t i = 0; i < 4; i++)
    {
        Chassis_Target_Wheel_Omega[i] = Robot.Chassis.Motor[i].Get_Target_Omega();
        Chassis_Now_Wheel_Omega[i] = Robot.Chassis.Motor[i].Get_Now_Omega();
    }
    DM_Encoder = (float)Motor_DM.Get_Now_Encoder();
    DM_Now_Angle = Motor_DM.Get_Now_Angle();
    DM_Now_Omega = Motor_DM.Get_Now_Omega();
    DM_Now_Current = Motor_DM.Get_Now_Current();
    DM_MOS_Temperature = Motor_DM.Get_Now_MOS_Temperature();
    DM_Rotor_Temperature = Motor_DM.Get_Now_Rotor_Temperature();
    DM_Target_Omega = Motor_DM.Get_Target_Omega();
    DM_Target_Current = Motor_DM.Get_Target_Current();
    DM_2_Now_Omega = Motor_DM_2.Get_Now_Omega();
    DM_2_Target_Omega = Motor_DM_2.Get_Target_Omega();

    Serialplot.TIM_1ms_Write_PeriodElapsedCallback();

    // 10ms任务
    static uint16_t mod10 = 0;
    mod10++;
    if(mod10 == 10)
    {
        mod10 = 0;
        
        // WS2812定时刷新
        BSP_WS2812.Rainbow();
        BSP_WS2812.TIM_10ms_Write_PeriodElapsedCallback();
    }

    // 15ms任务
    static uint16_t mod15 = 0;
    mod15++;
    if(mod15 == 15)
    {
        mod15 = 0;

        // Key扫描并更新按键状态
        Class_ArkKey::TIM_Update_PeriodElapsedCallback();
    }    

    // 100ms任务
    static uint16_t mod100 = 0;
    mod100++;
    if(mod100 == 100)
    {
        mod100 = 0;

        Robot.TIM_100ms_Alive_PeriodElapsedCallback();

        Motor_DM.TIM_100ms_Alive_PeriodElapsedCallback();
        Motor_DM_2.TIM_100ms_Alive_PeriodElapsedCallback();
    }
}

/**
 * @brief 3600s定时器回调函数
 */
void Task3600s_Callback()
{
    SYS_Timestamp.TIM_3600s_PeriodElapsedCallback();
}

/**
 * @brief 主程序任务初始化函数
 */
void Task_Init()
{
    // 初始化可控电源开关
    BSP_Power.Init(true, false, true);

    // 初始化时间戳
    SYS_Timestamp.Init(&htim5);
    // 初始化蜂鸣器
    BSP_Buzzer.Init();
    // 初始化Key
    Key.Init(GPIOA, GPIO_PIN_15);
    // 初始化WS2812
    BSP_WS2812.Init(&hspi6);
    // 初始化Serialplot
    Serialplot.Init(&huart10, 7, Serialplot_Rx_List);
    Serialplot.Set_Data(24,
                        &Waveform_Out,
                        &DR16_Left_X,
                        &DR16_Left_Y,
                        &DR16_Right_X,
                        &Chassis_Target_Velocity_X,
                        &Chassis_Target_Velocity_Y,
                        &Chassis_Target_Omega,
                        &Chassis_Now_Velocity_X,
                        &Chassis_Now_Velocity_Y,
                        &Chassis_Now_Omega,
                        &Chassis_Target_Wheel_Omega[0],
                        &Chassis_Target_Wheel_Omega[1],
                        &Chassis_Target_Wheel_Omega[2],
                        &Chassis_Target_Wheel_Omega[3],
                        &Chassis_Now_Wheel_Omega[0],
                        &Chassis_Now_Wheel_Omega[1],
                        &Chassis_Now_Wheel_Omega[2],
                        &Chassis_Now_Wheel_Omega[3],
                        &DM_Encoder,
                        &DM_Now_Angle,
                        &DM_Now_Omega,
                        &DM_Target_Omega,
                        &DM_2_Now_Omega,
                        &DM_2_Target_Omega);

    // 初始化波形
    Waveform.Init();
    Waveform.Sine(2.0f, 0.25f);

    // 初始化USB
    USB_Init(USB0_Callback);
    // 初始化TIM
    TIM_Init(&htim7, Task1ms_Callback);
    TIM_Init(&htim5, Task3600s_Callback);
    // 初始化UART
    UART_Init(&huart10, UART10_Callback);
    UART_Init(&huart5, UART5_Callback);
    // 初始化CAN
    CAN_Init(&hfdcan1, CAN1_Callback);
    // 初始化OSPI
    OSPI_Init(&hospi1, OSPI1_Callback);

    // 定时器中断初始化
    HAL_TIM_Base_Start_IT(&htim7);
    HAL_TIM_Base_Start_IT(&htim5);

    // 机器人交互类
    Robot.Init();

    // 初始化达妙电机
    Motor_DM.Init(&hfdcan1, Motor_DM_RX_ID_0x301);
    Motor_DM.Set_Control_Method(Motor_DM_Control_Method_OMEGA);
    Motor_DM.PID_Omega.Init(0.0f, 0.0f, 0.0f);

    Motor_DM_2.Init(&hfdcan1, Motor_DM_RX_ID_0x302);
    Motor_DM_2.Set_Control_Method(Motor_DM_Control_Method_OMEGA);
    Motor_DM_2.PID_Omega.Init(0.0f, 0.0f, 0.0f);

    // 初始化W25Q64JV
    BSP_W25Q64JV.Init(&hospi1);

    // 初始化BMI088并完成首次姿态解算
    if (!BSP_BMI088.Init())
    {
        Error_Handler();
        return;
    }

    // 设置初始化完成标志位
    init_finished = true;
}

/**
 * @brief 主程序任务循环函数
 */
void Task_Loop()
{
    // 更新IMU数据及姿态解算
    BSP_BMI088.Update();
}

/*----------------------------------------------------------------------------*/

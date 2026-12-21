/**
 * @file dvc_motor_dji.cpp
 * @author WangFongzhuo
 * @brief DJI电机的配置与操作
 * @version 2.0
 * @date 2026-11-30
 */

#include "dvc_motor_dji.h"
#include "stm32h7xx_hal.h"
#include "drv_can.h"
#include <limits>
#include <stdint.h>

// CAN发送缓冲区
// 维度	含义
// [3]	CAN1、CAN2、CAN3
// [4]	0x200、0x1FF、0x1FE、0x2FE
// [8]	每组 CAN 报文的 8 字节
static uint8_t CAN_Tx_Data[3][4][8] = {};

// 统一CAN发送函数
uint8_t Motor_DJI_CAN_Transmit(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DJI_CAN_TX_ID can_tx_id)
{
    if (hfdcan == nullptr)
    {
        return HAL_ERROR;
    }

    int8_t can_index = -1;
    int8_t group_index = -1;

    if (hfdcan->Instance == FDCAN1)
    {
        can_index = 0;
    }
    else if (hfdcan->Instance == FDCAN2)
    {
        can_index = 1;
    }
    else if (hfdcan->Instance == FDCAN3)
    {
        can_index = 2;
    }

    switch (can_tx_id)
    {
        case Motor_DJI_TX_ID_0x200: group_index = 0; break;
        case Motor_DJI_TX_ID_0x1FF: group_index = 1; break;
        case Motor_DJI_TX_ID_0x1FE: group_index = 2; break;
        case Motor_DJI_TX_ID_0x2FE: group_index = 3; break;
        default: return HAL_ERROR;
    }

    if (can_index < 0)
    {
        return HAL_ERROR;
    }

    return CAN_Transmit_Data(hfdcan, can_tx_id, CAN_Tx_Data[can_index][group_index], 8);
}

// 公共初始化
void Class_Motor_DJI::Init_Common(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DJI_CAN_RX_ID can_rx_id, Enum_Motor_DJI_CAN_TX_ID can_tx_id)
{
    CAN_Rx_ID = can_rx_id;

    if (hfdcan == nullptr)
    {
        return;
    }

    int8_t can_index = -1;
    int8_t group_index = -1;
    int8_t motor_index = -1;

    if (hfdcan->Instance == FDCAN1)
    {
        can_index = 0;
    }
    else if (hfdcan->Instance == FDCAN2)
    {
        can_index = 1;
    }
    else if (hfdcan->Instance == FDCAN3)
    {
        can_index = 2;
    }

    switch (can_tx_id)
    {
        case Motor_DJI_TX_ID_0x200:
            group_index = 0;
            if (can_rx_id >= Motor_DJI_RX_ID_0x201 && can_rx_id <= Motor_DJI_RX_ID_0x204)
            {
                motor_index = can_rx_id - Motor_DJI_RX_ID_0x201;
            }
            break;

        case Motor_DJI_TX_ID_0x1FF:
        case Motor_DJI_TX_ID_0x1FE:
            group_index = (can_tx_id == Motor_DJI_TX_ID_0x1FF) ? 1 : 2;
            if (can_rx_id >= Motor_DJI_RX_ID_0x205 && can_rx_id <= Motor_DJI_RX_ID_0x208)
            {
                motor_index = can_rx_id - Motor_DJI_RX_ID_0x205;
            }
            break;

        case Motor_DJI_TX_ID_0x2FE:
            group_index = 3;
            if (can_rx_id >= Motor_DJI_RX_ID_0x209 && can_rx_id <= Motor_DJI_RX_ID_0x20B)
            {
                motor_index = can_rx_id - Motor_DJI_RX_ID_0x209;
            }
            break;
    }

    if (can_index >= 0 && group_index >= 0 && motor_index >= 0)
    {
        Tx_Data = &CAN_Tx_Data[can_index][group_index][motor_index * 2];
    }
}

// CAN接收回调
void Class_Motor_DJI::CAN_RxCpltCallback(uint8_t *data)
{
    Flag++;
    Data_Process(data);
}

// 解析电机反馈的CAN数据
void Class_Motor_DJI::Data_Process(uint8_t *data)
{
    uint16_t encoder = ((uint16_t)data[0] << 8) | data[1];

    Rx_Data.Now_Encoder = encoder;

    // 第一帧建立编码器基准
    if (!Rx_Data.Encoder_Init_Flag)
    {
        Rx_Data.Pre_Encoder = encoder;

        Rx_Data.Total_Encoder = Use_Absolute_Encoder ? ((int64_t)encoder + Encoder_Offset) % ENCODER_NUM_PER_ROUND : 0;

        // 初始编码器角度归一化
        if (Rx_Data.Total_Encoder >= ENCODER_NUM_PER_ROUND / 2)
        {
            Rx_Data.Total_Encoder -= ENCODER_NUM_PER_ROUND;
        }
        else if (Rx_Data.Total_Encoder < -ENCODER_NUM_PER_ROUND / 2)
        {
            Rx_Data.Total_Encoder += ENCODER_NUM_PER_ROUND;
        }

        Rx_Data.Encoder_Init_Flag = true;
    }
    else
    {
        int32_t delta_encoder = (int32_t)encoder - (int32_t)Rx_Data.Pre_Encoder;

        // 编码器跨圈修正
        if (delta_encoder < -(ENCODER_NUM_PER_ROUND / 2))
        {
            delta_encoder += ENCODER_NUM_PER_ROUND;
        }
        else if (delta_encoder > ENCODER_NUM_PER_ROUND / 2)
        {
            delta_encoder -= ENCODER_NUM_PER_ROUND;
        }

        Rx_Data.Total_Encoder += delta_encoder;
        Rx_Data.Pre_Encoder = encoder;
    }

    Rx_Data.Now_Angle = (float)Rx_Data.Total_Encoder / ENCODER_NUM_PER_ROUND * 6.283185307179586f / Gearbox_Rate;

    int16_t omega = (int16_t)(((uint16_t)data[2] << 8) | data[3]);

    Rx_Data.Now_Omega = (float)omega * 0.104719755f / Gearbox_Rate;

    int16_t current = (int16_t)(((uint16_t)data[4] << 8) | data[5]);

    Rx_Data.Now_Current = (float)current / Current_To_Out;

    if (Has_Temperature_Feedback)
    {
        Rx_Data.Now_Temperature = (float)data[6];
    }
    else
    {
        Rx_Data.Now_Temperature = std::numeric_limits<float>::quiet_NaN();
    }
}

// 每100ms检测电机通信状态
void Class_Motor_DJI::TIM_100ms_Alive_PeriodElapsedCallback()
{
    if (Flag == Pre_Flag)
    {
        Motor_Status = Motor_DJI_Status_DISABLE;
    }
    else
    {
        Motor_Status = Motor_DJI_Status_ENABLE;
    }

    Pre_Flag = Flag;
}

// 统一控制周期回调
void Class_Motor_DJI::TIM_Calculate_PeriodElapsedCallback()
{
    if (Tx_Data == nullptr)
    {
        return;
    }

    if (Motor_Status == Motor_DJI_Status_DISABLE)
    {
        External_Angle_Flag = false;
        External_Omega_Flag = false;

        CAN_Tx_Current = 0;

        Tx_Data[0] = 0;
        Tx_Data[1] = 0;
        return;
    }

    PID_Calculate();

    float current = Target_Current + Feedforward_Current;

    // 限制电流指令在协议允许范围内
    if (current > Max_Current)
    {
        current = Max_Current;
    }
    else if (current < -Max_Current)
    {
        current = -Max_Current;
    }

    CAN_Tx_Current = (int16_t)(current * Current_To_Out);

    Tx_Data[0] = (uint8_t)((uint16_t)CAN_Tx_Current >> 8);
    Tx_Data[1] = (uint8_t)(CAN_Tx_Current & 0xFF);
}

// 实现电机三个控制模式
void Class_Motor_DJI::PID_Calculate()
{
    float angle_feedback = External_Angle_Flag ? Now_External_Angle : Rx_Data.Now_Angle;
    float omega_feedback = External_Omega_Flag ? Now_External_Omega : Rx_Data.Now_Omega;

    External_Angle_Flag = false;
    External_Omega_Flag = false;

    switch (Control_Method)
    {
        case Motor_DJI_Control_Method_CURRENT:
        {
            break;
        }

        case Motor_DJI_Control_Method_OMEGA:
        {
            PID_Omega.Set_Target(Target_Omega + Feedforward_Omega);
            PID_Omega.Set_Now(omega_feedback);
            PID_Omega.TIM_Adjust_PeriodElapsedCallback();

            Target_Current = PID_Omega.Get_Out();

            break;
        }

        case Motor_DJI_Control_Method_ANGLE:
        {
            PID_Angle.Set_Target(Target_Angle);
            PID_Angle.Set_Now(angle_feedback);
            PID_Angle.TIM_Adjust_PeriodElapsedCallback();

            Target_Omega = PID_Angle.Get_Out();

            PID_Omega.Set_Target(Target_Omega + Feedforward_Omega);
            PID_Omega.Set_Now(omega_feedback);
            PID_Omega.TIM_Adjust_PeriodElapsedCallback();

            Target_Current = PID_Omega.Get_Out();

            break;
        }
    }
}

// M3508电机初始化
void Class_Motor_DJI_M3508::Init(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DJI_CAN_RX_ID can_rx_id, float gearbox_rate)
{
    CAN_Tx_ID = (can_rx_id <= Motor_DJI_RX_ID_0x204) ? Motor_DJI_TX_ID_0x200 : Motor_DJI_TX_ID_0x1FF;

    Init_Common(hfdcan, can_rx_id, CAN_Tx_ID);
    Gearbox_Rate = gearbox_rate;
    Current_To_Out = 16384.0f / 20.0f;
    Max_Current = 20.0f;
    Current_To_Torque = 0.3f / (3591.0f / 187.0f);
}

// GM6020电机初始化
void Class_Motor_DJI_GM6020::Init(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DJI_CAN_RX_ID can_rx_id, float gearbox_rate, int32_t encoder_offset)
{
    CAN_Tx_ID = (can_rx_id <= Motor_DJI_RX_ID_0x208) ? Motor_DJI_TX_ID_0x1FE : Motor_DJI_TX_ID_0x2FE;

    Init_Common(hfdcan, can_rx_id, CAN_Tx_ID);
    Gearbox_Rate = gearbox_rate;
    Current_To_Out = 16384.0f / 3.0f;
    Max_Current = 3.0f;
    Current_To_Torque = 0.741f;

    Use_Absolute_Encoder = true;
    Encoder_Offset = encoder_offset;
}

// M2006电机初始化
void Class_Motor_DJI_M2006::Init(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DJI_CAN_RX_ID can_rx_id, float gearbox_rate)
{
    CAN_Tx_ID = (can_rx_id <= Motor_DJI_RX_ID_0x204) ? Motor_DJI_TX_ID_0x200 : Motor_DJI_TX_ID_0x1FF;

    Init_Common(hfdcan, can_rx_id, CAN_Tx_ID);
    Gearbox_Rate = gearbox_rate;
    Current_To_Out = 10000.0f / 10.0f;
    Max_Current = 10.0f;
    Current_To_Torque = 0.18f / 36.0f;

    Has_Temperature_Feedback = false;
}

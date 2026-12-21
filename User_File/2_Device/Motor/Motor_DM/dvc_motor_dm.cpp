
/**
 * @file dvc_motor_dm.cpp
 * @author WangFongzhuo
 * @brief DM电机一拖四模式的配置与操作
 * @version 1.0
 * @date 2026-12-05
 */

#include "dvc_motor_dm.h"
#include "stm32h7xx_hal.h"
#include "drv_can.h"
#include <stdint.h>

// CAN发送缓冲区
// 维度	含义
// [3] CAN1、CAN2、CAN3
// [2] 0x3FE、0x4FE
// [8] 每组CAN报文的8字节
static uint8_t CAN_Tx_Data[3][2][8] = {};

// 统一CAN发送函数
uint8_t Motor_DM_CAN_Transmit(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DM_CAN_TX_ID can_tx_id)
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
        case Motor_DM_TX_ID_0x3FE: group_index = 0; break;
        case Motor_DM_TX_ID_0x4FE: group_index = 1; break;
        default: return HAL_ERROR;
    }

    if (can_index < 0)
    {
        return HAL_ERROR;
    }

    return CAN_Transmit_Data(hfdcan, can_tx_id, CAN_Tx_Data[can_index][group_index], 8);
}

// 电机初始化
void Class_Motor_DM::Init_Common(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DM_CAN_RX_ID can_rx_id, float max_current, float current_to_torque, float current_direction, int32_t encoder_offset)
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

    uint8_t motor_id = can_rx_id - Motor_DM_RX_ID_0x301;

    group_index = motor_id / 4;
    motor_index = motor_id % 4;

    if (can_index >= 0 && group_index >= 0 && motor_index >= 0)
    {
        CAN_Tx_ID = (group_index == 0) ? Motor_DM_TX_ID_0x3FE : Motor_DM_TX_ID_0x4FE;
        Tx_Data = &CAN_Tx_Data[can_index][group_index][motor_index * 2];
    }

    Max_Current = max_current;
    Current_To_Out = current_direction * 16384.0f / Max_Current;
    Encoder_Offset = encoder_offset;
    Current_To_Torque = current_to_torque;
}

// CAN接收回调
void Class_Motor_DM::CAN_RxCpltCallback(uint8_t *data)
{
    Flag++;
    Data_Process(data);
}

// 解析电机反馈的CAN数据
void Class_Motor_DM::Data_Process(uint8_t *data)
{
    uint16_t encoder = ((uint16_t)data[0] << 8) | data[1];

    Rx_Data.Now_Encoder = encoder;

    // 第一帧建立编码器基准
    if (!Rx_Data.Encoder_Init_Flag)
    {
        Rx_Data.Pre_Encoder = encoder;

        Rx_Data.Total_Encoder = ((int64_t)encoder + Encoder_Offset) % ENCODER_NUM_PER_ROUND;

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

    Rx_Data.Now_Angle = (float)Rx_Data.Total_Encoder / ENCODER_NUM_PER_ROUND * 6.283185307179586f;

    int16_t omega = (int16_t)(((uint16_t)data[2] << 8) | data[3]);

    Rx_Data.Now_Omega = (float)omega * 0.00104719755f;

    int16_t current = (int16_t)(((uint16_t)data[4] << 8) | data[5]);

    Rx_Data.Now_Current = (float)current / 1000.0f;

    Rx_Data.Now_Rotor_Temperature = (float)data[6];
    Rx_Data.Now_MOS_Temperature = (float)data[7];
}

// 每100ms检测电机通信状态
void Class_Motor_DM::TIM_100ms_Alive_PeriodElapsedCallback()
{
    if (Flag == Pre_Flag)
    {
        Motor_Status = Motor_DM_Status_DISABLE;
    }
    else
    {
        Motor_Status = Motor_DM_Status_ENABLE;
    }

    Pre_Flag = Flag;
}

// 统一控制周期回调
void Class_Motor_DM::TIM_Calculate_PeriodElapsedCallback()
{
    if (Tx_Data == nullptr)
    {
        return;
    }

    if (Motor_Status == Motor_DM_Status_DISABLE)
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

    Tx_Data[0] = (uint8_t)(CAN_Tx_Current & 0xFF);
    Tx_Data[1] = (uint8_t)((uint16_t)CAN_Tx_Current >> 8);
}

// 实现电机三个控制模式
void Class_Motor_DM::PID_Calculate()
{
    float angle_feedback = External_Angle_Flag ? Now_External_Angle : Rx_Data.Now_Angle;
    float omega_feedback = External_Omega_Flag ? Now_External_Omega : Rx_Data.Now_Omega;

    External_Angle_Flag = false;
    External_Omega_Flag = false;

    switch (Control_Method)
    {
        case Motor_DM_Control_Method_CURRENT:
        {
            break;
        }

        case Motor_DM_Control_Method_OMEGA:
        {
            PID_Omega.Set_Target(Target_Omega + Feedforward_Omega);
            PID_Omega.Set_Now(omega_feedback);
            PID_Omega.TIM_Adjust_PeriodElapsedCallback();

            Target_Current = PID_Omega.Get_Out();

            break;
        }

        case Motor_DM_Control_Method_ANGLE:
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

// 4310 V1.1 V2 电机初始化
void Class_Motor_DM_4310_V1_1_V2::Init(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DM_CAN_RX_ID can_rx_id, int32_t encoder_offset)
{
    Class_Motor_DM::Init_Common(hfdcan, can_rx_id, 10.261194f, 1.029f, 1.0f, encoder_offset);
}

// 4310 V1.2 V4 电机初始化
void Class_Motor_DM_4310_V1_2_V4::Init(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DM_CAN_RX_ID can_rx_id, int32_t encoder_offset)
{
    Class_Motor_DM::Init_Common(hfdcan, can_rx_id, 20.522388f, 0.9272f, -1.0f, encoder_offset);
}

// 4310P V4 电机初始化
void Class_Motor_DM_4310P_V4::Init(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DM_CAN_RX_ID can_rx_id, int32_t encoder_offset)
{
    Class_Motor_DM::Init_Common(hfdcan, can_rx_id, 20.522388f, 0.9357f, -1.0f, encoder_offset);
}

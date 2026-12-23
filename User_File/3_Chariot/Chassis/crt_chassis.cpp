/**
 * @file crt_chassis.cpp
 * @author WangFongzhuo
 * @brief 全向底盘
 * @version 2.0
 * @date 2026-12-02
 * @note 底盘坐标系：X向前，Y向左，Z向上
 *       电机顺序（俯视，车头朝上）：
 *       Motor[0] 左前 0x201    Motor[3] 右前 0x204
 *       Motor[1] 左后 0x202    Motor[2] 右后 0x203
 */

#include "crt_chassis.h"
#include "dvc_motor_dji.h"
#include "stm32h7xx_hal.h"
#include <cmath>

// 底盘参数初始化
void Class_Chassis::Init(FDCAN_HandleTypeDef *hfdcan, float wheel_radius, float chassis_half_length, float chassis_half_width, float gearbox_rate, float wheel_max_omega)
{
    CAN_Handle = hfdcan;
    Wheel_Radius = wheel_radius;
    Chassis_Half_Length = chassis_half_length;
    Chassis_Half_Width = chassis_half_width;
    Gearbox_Rate = gearbox_rate;
    Wheel_Max_Omega = wheel_max_omega;

    Motor[0].Init(hfdcan, Motor_DJI_RX_ID_0x201, Gearbox_Rate);
    Motor[1].Init(hfdcan, Motor_DJI_RX_ID_0x202, Gearbox_Rate);
    Motor[2].Init(hfdcan, Motor_DJI_RX_ID_0x203, Gearbox_Rate);
    Motor[3].Init(hfdcan, Motor_DJI_RX_ID_0x204, Gearbox_Rate);

    Motor[0].PID_Omega.Init(3.2f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.002f);
    Motor[1].PID_Omega.Init(3.2f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.002f);
    Motor[2].PID_Omega.Init(3.2f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.002f);
    Motor[3].PID_Omega.Init(3.2f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.002f);
}

// 打包底盘电机CAN接收回调
void Class_Chassis::CAN_RxCpltCallback(uint32_t can_rx_id, uint8_t *data)
{
    switch (can_rx_id)
    {
        case 0x201:
            Motor[0].CAN_RxCpltCallback(data);
            break;

        case 0x202:
            Motor[1].CAN_RxCpltCallback(data);
            break;

        case 0x203:
            Motor[2].CAN_RxCpltCallback(data);
            break;

        case 0x204:
            Motor[3].CAN_RxCpltCallback(data);
            break;

        default:
            break;
    }
}

// 检测底盘电机通信
void Class_Chassis::TIM_100ms_Alive_PeriodElapsedCallback()
{
    for (uint8_t i = 0; i < 4; i++)
    {
        Motor[i].TIM_100ms_Alive_PeriodElapsedCallback();
    }
}

// 状态解算
void Class_Chassis::TIM_2ms_Resolution_PeriodElapsedCallback()
{
    for (uint8_t i = 0; i < 4; i++)
    {
        if (Motor[i].Get_Status() != Motor_DJI_Status_ENABLE)
        {
            Now_Velocity_X = 0.0f;
            Now_Velocity_Y = 0.0f;
            Now_Omega = 0.0f;
            return;
        }
    }

    Kinematics_Forward_Resolution();
}

// 控制回调函数
void Class_Chassis::TIM_2ms_Control_PeriodElapsedCallback()
{
    for (uint8_t i = 0; i < 4; i++)
    {
        if (Motor[i].Get_Status() != Motor_DJI_Status_ENABLE)
        {
            Chassis_Control_State = Chassis_Control_State_DISABLE;
            break;
        }
    }

    // 底盘失能处理
    if (Chassis_Control_State == Chassis_Control_State_DISABLE)
    {
        for (uint8_t i = 0; i < 4; i++)
        {
            Target_Wheel_Omega[i] = 0.0f;

            Motor[i].Set_Control_Method(Motor_DJI_Control_Method_CURRENT);
            Motor[i].Set_Target_Omega(0.0f);
            Motor[i].Set_Target_Current(0.0f);
            Motor[i].Set_Feedforward_Omega(0.0f);
            Motor[i].Set_Feedforward_Current(0.0f);

            Motor[i].TIM_Calculate_PeriodElapsedCallback();
        }

        return;
    }

    // 底盘正常控制
    Kinematics_Inverse_Resolution();

    for (uint8_t i = 0; i < 4; i++)
    {
        Motor[i].Set_Control_Method(Motor_DJI_Control_Method_OMEGA);

        Motor[i].Set_Target_Omega(Target_Wheel_Omega[i]);

        Motor[i].TIM_Calculate_PeriodElapsedCallback();
    }
}

// 底盘电机CAN集中发送
void Class_Chassis::CAN_Transmit()
{
    Motor_DJI_CAN_Transmit(CAN_Handle, Motor[0].Get_CAN_Tx_ID());
}

// 运动学逆解
void Class_Chassis::Kinematics_Inverse_Resolution()
{
    const float c = Inv_Sqrt_2;

    const float L = (Chassis_Half_Length + Chassis_Half_Width) * c;

    const float factor = 1.0f / Wheel_Radius;

    Target_Wheel_Omega[0] = factor * (-c * Target_Velocity_X + c * Target_Velocity_Y + L * Target_Omega);

    Target_Wheel_Omega[1] = factor * (-c * Target_Velocity_X - c * Target_Velocity_Y + L * Target_Omega);

    Target_Wheel_Omega[2] = factor * ( c * Target_Velocity_X - c * Target_Velocity_Y + L * Target_Omega);

    Target_Wheel_Omega[3] = factor * ( c * Target_Velocity_X + c * Target_Velocity_Y + L * Target_Omega);

    // 四轮等比例限速
    if (Wheel_Max_Omega > 0.0f)
    {
        float max_omega = 0.0f;

        for (uint8_t i = 0; i < 4; i++)
        {
            float omega = std::fabs(Target_Wheel_Omega[i]);

            if (omega > max_omega)
            {
                max_omega = omega;
            }
        }

        if (max_omega > Wheel_Max_Omega)
        {
            float scale = Wheel_Max_Omega / max_omega;

            for (uint8_t i = 0; i < 4; i++)
            {
                Target_Wheel_Omega[i] *= scale;
            }
        }
    }
}

// 运动学正解
void Class_Chassis::Kinematics_Forward_Resolution()
{
    const float w0 = Motor[0].Get_Now_Omega();
    const float w1 = Motor[1].Get_Now_Omega();
    const float w2 = Motor[2].Get_Now_Omega();
    const float w3 = Motor[3].Get_Now_Omega();

    const float L = (Chassis_Half_Length + Chassis_Half_Width) * Inv_Sqrt_2;

    const float k = Wheel_Radius * Inv_Sqrt_2 * 0.5f;

    Now_Velocity_X = k * (-w0 - w1 + w2 + w3);
    Now_Velocity_Y = k * ( w0 - w1 - w2 + w3);
    Now_Omega = Wheel_Radius * (w0 + w1 + w2 + w3) / (4.0f * L);
}
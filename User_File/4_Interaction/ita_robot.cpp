/**
 * @file ita_robot.cpp
 * @author WangFongzhuo
 * @brief 机器人交互与控制
 * @version 2.0
 * @date 2026-12-02
 */

#include "ita_robot.h"
#include "fdcan.h"

// 机器人初始化
void Class_Robot::Init()
{
    DR16.Init();
    Chassis.Init(&hfdcan1, 0.0775f, 0.202f, 0.202f, 268.0f / 17.0f, 50.0f);
}

// 1ms周期回调
void Class_Robot::TIM_1ms_Calculate_Callback()
{
    DR16.TIM_1ms_Alive_PeriodElapsedCallback();

    Chassis_Control();

    Chassis.TIM_1ms_Resolution_PeriodElapsedCallback();
    Chassis.TIM_1ms_Control_PeriodElapsedCallback();
}

// 100ms周期回调
void Class_Robot::TIM_100ms_Alive_PeriodElapsedCallback()
{
    Chassis.TIM_100ms_Alive_PeriodElapsedCallback();
}

// CAN集中发送
void Class_Robot::CAN_Transmit()
{
    Chassis.CAN_Transmit();
}

// 底盘控制
void Class_Robot::Chassis_Control()
{
    // 遥控器离线
    if (DR16.Get_Status() != DR16_Status_ENABLE)
    {
        Chassis.Set_Chassis_Control_State(Chassis_Control_State_DISABLE);

        Chassis.Set_Target_Velocity_X(0.0f);
        Chassis.Set_Target_Velocity_Y(0.0f);
        Chassis.Set_Target_Omega(0.0f);

        return;
    }

    // 遥控器在线，启用底盘正常控制
    Chassis.Set_Chassis_Control_State(Chassis_Control_State_NORMAL);

    Chassis.Set_Target_Velocity_X(DR16.Get_Left_Y() * Chassis_Max_Velocity_X);
    Chassis.Set_Target_Velocity_Y(-DR16.Get_Left_X() * Chassis_Max_Velocity_Y);
    Chassis.Set_Target_Omega(-DR16.Get_Right_X() * Chassis_Max_Omega);
}

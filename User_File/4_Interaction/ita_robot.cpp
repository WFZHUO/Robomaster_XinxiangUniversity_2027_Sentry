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

    Gimbal.Init(&hfdcan1, &hfdcan1);
}

// 1ms周期回调
void Class_Robot::TIM_1ms_Calculate_Callback()
{
    DR16.TIM_1ms_Alive_PeriodElapsedCallback();

    Gimbal_Control();

    Gimbal.TIM_1ms_Resolution_PeriodElapsedCallback();
    Gimbal.TIM_1ms_Control_PeriodElapsedCallback();
}

// 2ms周期回调
void Class_Robot::TIM_2ms_Calculate_Callback()
{
    Chassis_Control();

    Chassis.TIM_2ms_Resolution_PeriodElapsedCallback();
    Chassis.TIM_2ms_Control_PeriodElapsedCallback();
}


// 100ms周期回调
void Class_Robot::TIM_100ms_Alive_PeriodElapsedCallback()
{
    Chassis.TIM_100ms_Alive_PeriodElapsedCallback();

    Gimbal.TIM_100ms_Alive_PeriodElapsedCallback();
}

// CAN 1ms 集中发送
void Class_Robot::CAN_1ms_Transmit()
{
    Gimbal.CAN_Transmit();
}

// CAN 2ms 集中发送
void Class_Robot::CAN_2ms_Transmit()
{
    Chassis.CAN_Transmit();
}

// 底盘控制
void Class_Robot::Chassis_Control()
{
    constexpr float dead_zone = 10.0f / 660.0f;

    const float x = DR16.Get_Left_X();
    const float y = DR16.Get_Left_Y();
    const float yaw = DR16.Get_Yaw();

    // 遥控器离线
    if (DR16.Get_Status() != DR16_Status_ENABLE)
    {
        Chassis.Set_Chassis_Control_State(Chassis_Control_State_DISABLE);
    }
    // 遥控器上线，回中后使能
    else if (Chassis.Get_Chassis_Control_State() == Chassis_Control_State_DISABLE)
    {
        if (fabsf(x) <= dead_zone && fabsf(y) <= dead_zone && fabsf(yaw) <= dead_zone)
        {
            Chassis.Set_Chassis_Control_State(Chassis_Control_State_NORMAL);
        }
    }

    // 底盘失能
    if (Chassis.Get_Chassis_Control_State() == Chassis_Control_State_DISABLE)
    {
        Chassis.Set_Target_Velocity_X(0.0f);
        Chassis.Set_Target_Velocity_Y(0.0f);
        Chassis.Set_Target_Omega(0.0f);
        return;
    }

    // 底盘正常控制
    Chassis.Set_Target_Velocity_X(fabsf(y) <= dead_zone ? 0.0f : y * Chassis_Max_Velocity_X);
    Chassis.Set_Target_Velocity_Y(fabsf(x) <= dead_zone ? 0.0f : -x * Chassis_Max_Velocity_Y);
    Chassis.Set_Target_Omega(fabsf(yaw) <= dead_zone ? 0.0f : -yaw * Chassis_Max_Omega);
}

// 云台控制
void Class_Robot::Gimbal_Control()
{
    // 遥控器离线
    if (DR16.Get_Status() != DR16_Status_ENABLE)
    {
        Gimbal.Set_Yaw_Reference_Omega(0.0f);
        Gimbal.Set_Pitch_Reference_Omega(0.0f);
        Gimbal.Set_Gimbal_Control_State(Gimbal_Control_State_DISABLE);
        return;
    }

    const auto lever = DR16.Get_Left_Switch();

    // 首次上线自动请求使能，由云台检查姿态并恢复折叠
    if (Gimbal.Get_Gimbal_State() == Gimbal_State_INIT)
    {
        Last_Left_Switch = lever;
        Gimbal.Set_Gimbal_Command(Gimbal_Command_FOLD);
        Gimbal.Set_Gimbal_Control_State(Gimbal_Control_State_NORMAL);
        return;
    }

    if (Gimbal.Get_Gimbal_Control_State() != Gimbal_Control_State_NORMAL) return;

    // 拨杆按变化沿处理，摇杆每个周期都要读取
    if (lever != Last_Left_Switch)
    {
        Last_Left_Switch = lever;
        if (lever == DR16_Switch_Status_TRIG_MIDDLE_UP) Gimbal.Set_Gimbal_Command(Gimbal_Command_UNFOLD);
        else if (lever == DR16_Switch_Status_TRIG_UP_MIDDLE) Gimbal.Set_Gimbal_Command(Gimbal_Command_FOLD);
    }

    // 仅在完全展开后接收右摇杆指令
    if (Gimbal.Get_Gimbal_State() != Gimbal_State_WORKING)
    {
        Gimbal.Set_Yaw_Reference_Omega(0.0f);
        Gimbal.Set_Pitch_Reference_Omega(0.0f);
        return;
    }

    constexpr float dt = 0.001f;
    constexpr float dead_zone = 0.03f;
    constexpr float yaw_max_omega = 2.0f;
    constexpr float pitch_max_omega = 1.0f;

    // 手动目标在Pitch安全范围内各留1°，避免编码器量化或超调触发互锁
    constexpr float deg_to_rad = 3.141592654f / 180.0f;
    constexpr float pitch_min = -9.0f * deg_to_rad;
    constexpr float pitch_max = 19.0f * deg_to_rad;

    const float x = DR16.Get_Right_X();
    const float y = DR16.Get_Right_Y();
    const float yaw_omega = fabsf(x) < dead_zone ? 0.0f : -x * yaw_max_omega;
    const float pitch_omega = fabsf(y) < dead_zone ? 0.0f : y * pitch_max_omega;

    // 角速度积分为目标角，松杆保持目标角
    const float yaw = Gimbal.Get_Target_Yaw_Mechanical_Angle() + yaw_omega * dt;
    const float pitch = Gimbal.Get_Target_Pitch_Mechanical_Angle() + pitch_omega * dt;
    Gimbal.Set_Target_Yaw_Mechanical_Angle(yaw);
    Gimbal.Set_Target_Pitch_Mechanical_Angle(fminf(fmaxf(pitch, pitch_min), pitch_max));
    Gimbal.Set_Yaw_Reference_Omega(yaw_omega);
    Gimbal.Set_Pitch_Reference_Omega(pitch > pitch_min && pitch < pitch_max ? pitch_omega : 0.0f);
}
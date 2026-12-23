/**
 * @file crt_gimbal.cpp
 * @author WangFongzhuo
 * @brief 三自由度折叠云台
 * @version 1.0
 * @date 2026-12-11
 */

#include "crt_gimbal.h"
#include "alg_angle_planner.h"
#include "dvc_motor_dm.h"
#include "stm32h7xx_hal.h"
#include <math.h>

// 云台初始化
void Class_Gimbal::Init(FDCAN_HandleTypeDef *yaw_hfdcan, FDCAN_HandleTypeDef *pitch_hfdcan)
{
    Yaw_CAN_Handle = yaw_hfdcan;
    Pitch_CAN_Handle = pitch_hfdcan;

    Motor_Yaw.Init(Yaw_CAN_Handle, Motor_DM_RX_ID_0x303, Yaw_Encoder_Offset);
    Motor_Pitch.Init(Pitch_CAN_Handle, Motor_DM_RX_ID_0x301, Pitch_Encoder_Offset);
    Motor_Fold_Pitch.Init(Pitch_CAN_Handle, Motor_DM_RX_ID_0x302, Fold_Pitch_Encoder_Offset);

    // Yaw PID
    Motor_Yaw.PID_Angle.Init(14.0f, 0.0f, 0.0f);
    Motor_Yaw.PID_Angle.Set_Out_Max(10.0f);
    Motor_Yaw.PID_Omega.Init(1.2f, 7.0f, 0.0f);
    Motor_Yaw.PID_Omega.Set_Out_Max(3.0f);

    // Pitch PID
    Motor_Pitch.PID_Angle.Init(22.0f, 0.0f, 0.0f);
    Motor_Pitch.PID_Angle.Set_Out_Max(10.0f);
    Motor_Pitch.PID_Omega.Init(1.3f, 3.0f, 0.0f);
    Motor_Pitch.PID_Omega.Set_Out_Max(5.0f - Pitch_Gravity_FF);

    // Fold_Pitch PID
    Motor_Fold_Pitch.PID_Angle.Init(20.0f, 0.0f, 0.0f);
    Motor_Fold_Pitch.PID_Angle.Set_Out_Max(10.0f);
    Motor_Fold_Pitch.PID_Omega.Init(1.7f, 1.7f, 0.0f);
    Motor_Fold_Pitch.PID_Omega.Set_Out_Max(3.0f);
}

// 云台电机CAN接收回调
void Class_Gimbal::CAN_RxCpltCallback(FDCAN_HandleTypeDef *hfdcan, uint32_t can_rx_id, uint8_t *data)
{
    if (hfdcan == Yaw_CAN_Handle && can_rx_id == Motor_Yaw.Get_CAN_Rx_ID())
    {
        Motor_Yaw.CAN_RxCpltCallback(data);
    }
    else if (hfdcan == Pitch_CAN_Handle && can_rx_id == Motor_Pitch.Get_CAN_Rx_ID())
    {
        Motor_Pitch.CAN_RxCpltCallback(data);
    }
    else if (hfdcan == Pitch_CAN_Handle && can_rx_id == Motor_Fold_Pitch.Get_CAN_Rx_ID())
    {
        Motor_Fold_Pitch.CAN_RxCpltCallback(data);
    }
}

// 检测云台电机通信
void Class_Gimbal::TIM_100ms_Alive_PeriodElapsedCallback()
{
    Motor_Yaw.TIM_100ms_Alive_PeriodElapsedCallback();
    Motor_Pitch.TIM_100ms_Alive_PeriodElapsedCallback();
    Motor_Fold_Pitch.TIM_100ms_Alive_PeriodElapsedCallback();
}

// 云台状态解算
void Class_Gimbal::TIM_1ms_Resolution_PeriodElapsedCallback()
{
    // Yaw及Fold_Pitch机械角度
    Now_Yaw_Mechanical_Angle = Motor_Yaw.Get_Now_Angle();
    Now_Fold_Pitch_Mechanical_Angle = Motor_Fold_Pitch.Get_Now_Angle();

    // 四连杆主动杆角度
    float alpha = Fold_Alpha_Offset - Now_Fold_Pitch_Mechanical_Angle;

    // C点坐标
    float cx = Link_AB + Link_BC * cosf(alpha);
    float cy = Link_BC * sinf(alpha);

    // AC距离
    float ac = sqrtf(cx * cx + cy * cy);

    // 四连杆从动杆角度
    float beta = atan2f(cy, cx) - acosf((Link_AD * Link_AD + ac * ac - Link_CD * Link_CD) / (2.0f * Link_AD * ac));

    // 四连杆引起的Pitch耦合角度
    Pitch_Coupling_Angle = beta - Fold_Beta_Offset;

    // Pitch机械角度（四连杆耦合补偿）
    Now_Pitch_Mechanical_Angle = Motor_Pitch.Get_Now_Angle() + Pitch_Coupling_Angle;

    // 四连杆中间连杆CD的坐标分量
    float dx = Link_AD * cosf(beta) - cx;
    float dy = Link_AD * sinf(beta) - cy;

    // 四连杆运动学雅可比 dβ/dα
    Pitch_Coupling_Jacobian  = Link_BC * (-dx * sinf(alpha) + dy * cosf(alpha)) / (Link_AD * (-dx * sinf(beta) + dy * cosf(beta)));

    // 机械角速度
    Now_Yaw_Mechanical_Omega = Motor_Yaw.Get_Now_Omega();
    Now_Fold_Pitch_Mechanical_Omega = Motor_Fold_Pitch.Get_Now_Omega();

    // Pitch机械角速度（四连杆耦合补偿）
    Now_Pitch_Mechanical_Omega = Motor_Pitch.Get_Now_Omega() - Pitch_Coupling_Jacobian * Now_Fold_Pitch_Mechanical_Omega;                  
}

// 云台轴失能
static void Zero_Current_Control(Class_Motor_DM &motor)
{
    motor.Set_Control_Method(Motor_DM_Control_Method_CURRENT);
    motor.Set_Target_Angle(0.0f);
    motor.Set_Target_Omega(0.0f);
    motor.Set_Target_Current(0.0f);
    motor.Set_Feedforward_Omega(0.0f);
    motor.Set_Feedforward_Current(0.0f);
    motor.PID_Angle.Clear();
    motor.PID_Omega.Clear();
    motor.TIM_Calculate_PeriodElapsedCallback();
}

// 1ms云台控制
void Class_Gimbal::TIM_1ms_Control_PeriodElapsedCallback()
{
    // Yaw相对最近零位的偏角
    const float yaw_error = remainderf(Now_Yaw_Mechanical_Angle, 6.283185307f);

    if (!Check_Enable(yaw_error))
    {
        Yaw_Reference_Omega = 0.0f;
        Pitch_Reference_Omega = 0.0f;
        Fold_Pitch_Reference_Omega = 0.0f;
        Zero_Current_Control(Motor_Yaw);
        Zero_Current_Control(Motor_Pitch);
        Zero_Current_Control(Motor_Fold_Pitch);
        return;
    }

    const bool can_return_yaw = Update_State_And_Interlock(yaw_error);

    Struct_Gimbal_Target target = {};

    Calculate_Target(target, yaw_error, can_return_yaw);

    Output_Target(target);
}

// 使能检查
bool Class_Gimbal::Check_Enable(float yaw_error)
{
    if (Gimbal_Control_State == Gimbal_Control_State_DISABLE ||
        Init_State == Init_State_LOCKED ||
        Motor_Yaw.Get_Status() != Motor_DM_Status_ENABLE ||
        Motor_Pitch.Get_Status() != Motor_DM_Status_ENABLE ||
        Motor_Fold_Pitch.Get_Status() != Motor_DM_Status_ENABLE)
    {
        Gimbal_Control_State = Gimbal_Control_State_DISABLE;
        if (Init_State != Init_State_WAIT_ENABLE)
        {
            Init_State = Init_State_LOCKED;
        }
        return false;
    }

    if (Init_State != Init_State_WAIT_ENABLE) return true;

    const bool yaw_ok = fabsf(yaw_error) <= Init_Yaw_Max_Angle;
    const bool fp_ok = (Now_Fold_Pitch_Mechanical_Angle >= Init_Fold_Pitch_Min_Angle) && (Now_Fold_Pitch_Mechanical_Angle <= Init_Fold_Pitch_Max_Angle);
    const bool pitch_ok = (Motor_Pitch.Get_Now_Encoder() >= (Init_Pitch_Encoder - Init_Pitch_Encoder_Error)) && (Motor_Pitch.Get_Now_Encoder() <= (Init_Pitch_Encoder + Init_Pitch_Encoder_Error));

    if (!yaw_ok || !fp_ok || !pitch_ok)
    {
        Init_State = Init_State_LOCKED;
        Gimbal_Control_State = Gimbal_Control_State_DISABLE;
        return false;
    }

    Yaw_Hold_Angle = Now_Yaw_Mechanical_Angle;
    Init_State = Init_State_RECOVER_FP;
    return true;
}

// 状态切换和Yaw回正共用同一组到位条件。返回本拍是否允许Yaw回正。
bool Class_Gimbal::Update_State_And_Interlock(float yaw_error)
{
    const bool want_unfold = Gimbal_Command == Gimbal_Command_UNFOLD;
    const Enum_Gimbal_State moving = want_unfold ? Gimbal_State_UNFOLDING : Gimbal_State_FOLDING;

    // 判断Yaw和Pitch是否到位
    const bool yaw_centered = fabsf(yaw_error) <= Yaw_Fold_Reach_Error && fabsf(Now_Yaw_Mechanical_Omega) <= Yaw_Fold_Reach_Omega;
    const bool pitch_level = fabsf(Now_Pitch_Mechanical_Angle) <= Pitch_Fold_Reach_Error && fabsf(Now_Pitch_Mechanical_Omega) <= Pitch_Fold_Reach_Omega;
    
    const bool centered = yaw_centered && pitch_level;  // 两轴回中完成
    const bool pitch_safe = Now_Pitch_Mechanical_Angle >= Pitch_Min_Angle && Now_Pitch_Mechanical_Angle <= Pitch_Max_Angle; // Pitch 处于工作范围

    // FP解锁时必须从折叠侧到位。已展开后，角度和速度各允许多一格反馈误差。
    constexpr float angle_step = 6.283185307f / 8192.0f;
    constexpr float speed_step = 0.00104719755f;

    const float fp = Now_Fold_Pitch_Mechanical_Angle;
    const float fp_speed = fabsf(Now_Fold_Pitch_Mechanical_Omega);
    const float fp_error = fp - Fold_Pitch_Max_Angle;

    const bool fp_still = fp_speed <= Fold_Pitch_Reach_Omega;
    const bool fp_folded = fp_still && fabsf(fp - Fold_Pitch_Min_Angle) <= Fold_Pitch_Reach_Error;
    const bool fp_unfolded = fp_still && fp_error >= -Fold_Pitch_Reach_Error && fp_error <= 0.0f;

    const bool fp_top_held = fp_error >= -Fold_Pitch_Reach_Error && fp_error <= angle_step && fp_speed <= Fold_Pitch_Reach_Omega + speed_step;

    const bool was_working = Gimbal_State == Gimbal_State_WORKING;

    switch (Gimbal_State)
    {
        case Gimbal_State_INIT:
            if (!fp_folded) break;
            Init_State = Init_State_READY;  // FP到位后才允许Pitch上力
            if (centered) Gimbal_State = Gimbal_State_FOLDED;
            break;

        case Gimbal_State_FOLDED:
            if (want_unfold && fp_folded && centered) Gimbal_State = Gimbal_State_UNFOLDING;
            break;

        case Gimbal_State_UNFOLDING:
        case Gimbal_State_FOLDING:
        {
            constexpr float pause_angle = 5.0f * Deg_To_Rad;
            const bool aligned = fabsf(yaw_error) <= pause_angle &&
                                 fabsf(Now_Pitch_Mechanical_Angle) <= pause_angle;
            if (!aligned)
            {
                Start_Return(fp, yaw_error);  // 中途暂停，保持当前位置
                Gimbal_State = Gimbal_State_FOLDING_PREPARE;
            }
            else if (want_unfold && fp_unfolded && centered) Gimbal_State = Gimbal_State_WORKING;
            else if (!want_unfold && fp_folded && centered) Gimbal_State = Gimbal_State_FOLDED;
            else Gimbal_State = moving;
            break;
        }

        case Gimbal_State_WORKING:
            if (want_unfold && fp_top_held && pitch_safe) break;
            Start_Return(Fold_Pitch_Max_Angle, yaw_error);
            Gimbal_State = Gimbal_State_FOLDING_PREPARE;
            break;

        case Gimbal_State_FOLDING_PREPARE:
        {
            // 取消折叠时，若FP仍在展开位，直接恢复工作。
            if (want_unfold && fp_unfolded && pitch_safe)
            {
                Gimbal_State = Gimbal_State_WORKING;
                break;
            }

            // 轨迹完成且实测回中后，才允许FP继续运动。
            const bool returned = Yaw_Return_Error == 0.0f && Yaw_Reference_Omega == 0.0f &&
                                  Target_Pitch_Mechanical_Angle == 0.0f && Pitch_Reference_Omega == 0.0f;
            if (!returned || !centered) break;

            if (Fold_Pitch_Hold_Angle == Fold_Pitch_Max_Angle)
            {
                if (!want_unfold && fp_top_held) Gimbal_State = Gimbal_State_FOLDING;
            }
            else if (fp_still) Gimbal_State = moving;
            break;
        }
    }

    // 工作态首拍接住当前姿态，随后由遥控器更新目标。
    if (Gimbal_State == Gimbal_State_WORKING && !was_working)
    {
        Target_Yaw_Mechanical_Angle = Now_Yaw_Mechanical_Angle;
        Target_Pitch_Mechanical_Angle = Now_Pitch_Mechanical_Angle;
        Yaw_Reference_Omega = 0.0f;
        Pitch_Reference_Omega = 0.0f;
    }

    // 顶端允许大角度回正。其余位置需要Pitch水平，Yaw只能小角度回正。
    const bool folding_from_top = Gimbal_State == Gimbal_State_FOLDING_PREPARE && !want_unfold && Fold_Pitch_Hold_Angle == Fold_Pitch_Max_Angle && fp_top_held;
    if (fp_unfolded || folding_from_top) return pitch_safe;
    return pitch_level && fabsf(yaw_error) <= Yaw_Fold_Return_Range;
}

// 回中起点取实测角度和速度。固定本次Yaw零位，避免经过半圈时换向。
void Class_Gimbal::Start_Return(float fp_hold, float yaw_error)
{
    Fold_Pitch_Hold_Angle = fp_hold;
    Yaw_Hold_Angle = Now_Yaw_Mechanical_Angle;
    Target_Yaw_Mechanical_Angle = Now_Yaw_Mechanical_Angle - yaw_error;
    Yaw_Return_Error = yaw_error;
    Yaw_Reference_Omega = Now_Yaw_Mechanical_Omega;

    // Pitch初速度不能超过剩余行程内能刹住的速度。
    const float speed = Now_Pitch_Mechanical_Omega;
    const float room = speed > 0.0f ? Pitch_Max_Angle - Now_Pitch_Mechanical_Angle
                                    : Now_Pitch_Mechanical_Angle - Pitch_Min_Angle;
    const float safe_speed = sqrtf(2.0f * Pitch_Return_Acceleration * fmaxf(room, 0.0f));
    Target_Pitch_Mechanical_Angle = Now_Pitch_Mechanical_Angle;
    Pitch_Reference_Omega = copysignf(fminf(fabsf(speed), safe_speed), speed);
}

// 先规划FP，再根据同一拍的状态生成Yaw和Pitch目标。
void Class_Gimbal::Calculate_Target(Struct_Gimbal_Target &target, float yaw_error, bool can_return_yaw)
{
    // FP收展时平滑加减速，反向时沿用上一拍的速度。
    if (Gimbal_State == Gimbal_State_UNFOLDING || Gimbal_State == Gimbal_State_FOLDING)
    {
        const float goal = Gimbal_State == Gimbal_State_UNFOLDING ? Fold_Pitch_Max_Angle : Fold_Pitch_Min_Angle;
        Plan_Angle_1ms(Target_Fold_Pitch_Mechanical_Angle, Fold_Pitch_Reference_Omega, goal,
                       2.0f, 4.0f, Fold_Pitch_Min_Angle, Fold_Pitch_Max_Angle);
    }
    else
    {
        float hold = Fold_Pitch_Min_Angle;
        if (Gimbal_State == Gimbal_State_WORKING) hold = Fold_Pitch_Max_Angle;
        if (Gimbal_State == Gimbal_State_FOLDING_PREPARE) hold = Fold_Pitch_Hold_Angle;
        Target_Fold_Pitch_Mechanical_Angle = fminf(fmaxf(hold, Fold_Pitch_Min_Angle), Fold_Pitch_Max_Angle);
        Fold_Pitch_Reference_Omega = 0.0f;
    }
    target.Fold_Pitch_Angle = Target_Fold_Pitch_Mechanical_Angle;

    // 上电恢复期间，Yaw保持，Pitch由输出层置零电流。
    target.Yaw_Angle = Yaw_Hold_Angle;
    if (Init_State != Init_State_READY)
    {
        Yaw_Reference_Omega = 0.0f;
        Pitch_Reference_Omega = 0.0f;
        return;
    }

    // 工作态沿用交互层给定的速度，Pitch限位时只允许向内运动。
    if (Gimbal_State == Gimbal_State_WORKING)
    {
        target.Yaw_Angle = Target_Yaw_Mechanical_Angle;
        target.Pitch_Angle = fminf(fmaxf(Target_Pitch_Mechanical_Angle, Pitch_Min_Angle), Pitch_Max_Angle);
        if (target.Pitch_Angle >= Pitch_Max_Angle && Pitch_Reference_Omega > 0.0f) Pitch_Reference_Omega = 0.0f;
        if (target.Pitch_Angle <= Pitch_Min_Angle && Pitch_Reference_Omega < 0.0f) Pitch_Reference_Omega = 0.0f;
        return;
    }

    // 回中时直接在同一组参考速度上推进轨迹。
    if (Gimbal_State == Gimbal_State_FOLDING_PREPARE)
    {
        Plan_Angle_1ms(Target_Pitch_Mechanical_Angle, Pitch_Reference_Omega, 0.0f,
                       0.8f, Pitch_Return_Acceleration, Pitch_Min_Angle, Pitch_Max_Angle);

        if (can_return_yaw)
        {
            Yaw_Hold_Angle = Now_Yaw_Mechanical_Angle;
            Plan_Angle_1ms(Yaw_Return_Error, Yaw_Reference_Omega, 0.0f, 1.5f, 3.0f);
        }
        else
        {
            Yaw_Return_Error = Yaw_Hold_Angle - Target_Yaw_Mechanical_Angle;
            Yaw_Reference_Omega = 0.0f;
        }

        target.Yaw_Angle = Target_Yaw_Mechanical_Angle + Yaw_Return_Error;
        target.Pitch_Angle = Target_Pitch_Mechanical_Angle;
        return;
    }

    // 其余状态下两轴不主动给速度，Pitch的四连杆补偿仍由输出层计算。
    Yaw_Reference_Omega = 0.0f;
    Pitch_Reference_Omega = 0.0f;
    if (can_return_yaw)
    {
        Yaw_Hold_Angle = Now_Yaw_Mechanical_Angle;
        target.Yaw_Angle = Now_Yaw_Mechanical_Angle - yaw_error;
    }
}

// 电机控制层
void Class_Gimbal::Output_Target(const Struct_Gimbal_Target &target)
{
    // FP
    float fp_ff = Fold_Pitch_Omega_FF_K * Fold_Pitch_Reference_Omega;
    Motor_Fold_Pitch.Set_Control_Method(Motor_DM_Control_Method_ANGLE);
    Motor_Fold_Pitch.Set_Target_Angle(target.Fold_Pitch_Angle);
    Motor_Fold_Pitch.Set_Feedforward_Omega(fp_ff);
    Motor_Fold_Pitch.TIM_Calculate_PeriodElapsedCallback();

    // Yaw
    Motor_Yaw.Set_Control_Method(Motor_DM_Control_Method_ANGLE);
    Motor_Yaw.Set_Target_Angle(target.Yaw_Angle);
    Motor_Yaw.Set_Feedforward_Omega(Yaw_Omega_FF_K * Yaw_Reference_Omega);
    Motor_Yaw.TIM_Calculate_PeriodElapsedCallback();

    // Pitch
    // 上电恢复时，FP到达折叠位前保持 Pitch 零电流。
    if (Init_State != Init_State_READY)
    {
        Zero_Current_Control(Motor_Pitch);
        return;
    }
    float fp_omega = Motor_Fold_Pitch.Get_Target_Omega() + fp_ff;
    float coupling_omega = Pitch_Coupling_Jacobian * fp_omega;
    Motor_Pitch.Set_Control_Method(Motor_DM_Control_Method_ANGLE);
    Motor_Pitch.Set_Target_Angle(target.Pitch_Angle - Pitch_Coupling_Angle);
    Motor_Pitch.Set_Feedforward_Omega(Pitch_Omega_FF_K * (Pitch_Reference_Omega + coupling_omega));
    Motor_Pitch.Set_Feedforward_Current(Pitch_Gravity_FF);
    Motor_Pitch.TIM_Calculate_PeriodElapsedCallback();
}

// 云台电机CAN集中发送
void Class_Gimbal::CAN_Transmit()
{
    // 首先发送 Yaw 控制报文
    Motor_DM_CAN_Transmit(Yaw_CAN_Handle, Motor_Yaw.Get_CAN_Tx_ID());

    // 判断 Pitch 是否需要额外发送
    if (Pitch_CAN_Handle != Yaw_CAN_Handle || Motor_Pitch.Get_CAN_Tx_ID() != Motor_Yaw.Get_CAN_Tx_ID())
    {
        Motor_DM_CAN_Transmit(Pitch_CAN_Handle, Motor_Pitch.Get_CAN_Tx_ID());
    }

    // 判断 Fold_Pitch 是否需要额外发送
    if (Motor_Fold_Pitch.Get_CAN_Tx_ID() != Motor_Pitch.Get_CAN_Tx_ID() && (Pitch_CAN_Handle != Yaw_CAN_Handle || Motor_Fold_Pitch.Get_CAN_Tx_ID() != Motor_Yaw.Get_CAN_Tx_ID()))
    {
        Motor_DM_CAN_Transmit(Pitch_CAN_Handle, Motor_Fold_Pitch.Get_CAN_Tx_ID());
    }
}
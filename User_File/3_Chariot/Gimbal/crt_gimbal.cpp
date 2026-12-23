/**
 * @file crt_gimbal.cpp
 * @author WangFongzhuo
 * @brief 三自由度折叠云台
 * @version 1.0
 * @date 2026-12-11
 */

#include "crt_gimbal.h"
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

// 失能和上电恢复共用。先清除闭环与前馈，再计算本周期的零电流输出。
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

// 1ms云台控制。Yaw回正误差取相对最近零位的有符号角度。
void Class_Gimbal::TIM_1ms_Control_PeriodElapsedCallback()
{
    const float yaw_error = remainderf(Now_Yaw_Mechanical_Angle, 6.283185307f);

    // 失能时仍需刷新三轴输出，避免沿用上一周期的电流。
    if (!Check_Enable(yaw_error))
    {
        Fold_Pitch_Reference_Omega = 0.0f;
        Zero_Current_Control(Motor_Yaw);
        Zero_Current_Control(Motor_Pitch);
        Zero_Current_Control(Motor_Fold_Pitch);
        return;
    }

    const Struct_Gimbal_Target target = Update_State_And_Targets(yaw_error);
    Motor_Control(target);
}

// 首次使能前允许等待电机上线。首次姿态检查失败或通过检查后失能，均锁定到复位。
bool Class_Gimbal::Check_Enable(float yaw_error)
{
    const bool online = Motor_Yaw.Get_Status() == Motor_DM_Status_ENABLE &&
                        Motor_Pitch.Get_Status() == Motor_DM_Status_ENABLE &&
                        Motor_Fold_Pitch.Get_Status() == Motor_DM_Status_ENABLE;

    if (!online || Init_State == Init_State_LOCKED) Gimbal_Control_State = Gimbal_Control_State_DISABLE;

    if (Gimbal_Control_State == Gimbal_Control_State_DISABLE)
    {
        if (Init_State != Init_State_WAIT_ENABLE) Init_State = Init_State_LOCKED;
        return false;
    }

    if (Init_State != Init_State_WAIT_ENABLE) return true;

    // 首次使能时检查折叠姿态。Pitch可能贴合AP，直接检查编码器。
    const int32_t pitch_encoder = Motor_Pitch.Get_Now_Encoder();
    const bool yaw_ok = fabsf(yaw_error) <= Init_Yaw_Max_Angle;
    const bool fp_ok = Now_Fold_Pitch_Mechanical_Angle >= Init_Fold_Pitch_Min_Angle && Now_Fold_Pitch_Mechanical_Angle <= Init_Fold_Pitch_Max_Angle;
    const bool pitch_ok = pitch_encoder >= Init_Pitch_Encoder - Init_Pitch_Encoder_Error && pitch_encoder <= Init_Pitch_Encoder + Init_Pitch_Encoder_Error;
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

// 按切换后的状态分配本周期目标。首次解锁与展开后的保持分别判定。
Class_Gimbal::Struct_Gimbal_Target Class_Gimbal::Update_State_And_Targets(float yaw_error)
{
    // 收展途中任一轴偏差超过5°时暂停，起步、恢复和到位仍按各轴原有容差及速度判断
    constexpr float pause_error = 5.0f * Deg_To_Rad;
    const bool within_motion_range = fabsf(yaw_error) <= pause_error && fabsf(Now_Pitch_Mechanical_Angle) <= pause_error;
    const bool yaw_ready = fabsf(yaw_error) <= Yaw_Fold_Reach_Error && fabsf(Now_Yaw_Mechanical_Omega) <= Yaw_Fold_Reach_Omega;
    const bool pitch_ready = fabsf(Now_Pitch_Mechanical_Angle) <= Pitch_Fold_Reach_Error && fabsf(Now_Pitch_Mechanical_Omega) <= Pitch_Fold_Reach_Omega;
    const bool ready = yaw_ready && pitch_ready;
    const bool pitch_safe = Now_Pitch_Mechanical_Angle >= Pitch_Min_Angle && Now_Pitch_Mechanical_Angle <= Pitch_Max_Angle;

    const float fp_error = Now_Fold_Pitch_Mechanical_Angle - Fold_Pitch_Max_Angle;
    const float fp_speed = fabsf(Now_Fold_Pitch_Mechanical_Omega);
    const bool fp_still = fp_speed <= Fold_Pitch_Reach_Omega;
    const bool fp_folded = fp_still && fabsf(Now_Fold_Pitch_Mechanical_Angle - Fold_Pitch_Min_Angle) <= Fold_Pitch_Reach_Error;

    // 首次展开和重新解锁均要求 FP 从折叠侧到位。
    const bool fp_unfolded = fp_still && fp_error >= -Fold_Pitch_Reach_Error && fp_error <= 0.0f;

    // 已展开后，死点正侧和速度阈值各留一格 DM 反馈余量，目标仍限制在 0°。
    constexpr float fp_angle_step = 6.283185307f / 8192.0f;
    constexpr float fp_speed_step = 0.00104719755f;
    const bool fp_top_held = fp_error >= -Fold_Pitch_Reach_Error && fp_error <= fp_angle_step &&
                             fp_speed <= Fold_Pitch_Reach_Omega + fp_speed_step;
    const bool unfold = Gimbal_Command == Gimbal_Command_UNFOLD;
    const Enum_Gimbal_State moving_state = unfold ? Gimbal_State_UNFOLDING : Gimbal_State_FOLDING;
    const Enum_Gimbal_State previous_state = Gimbal_State;

    switch (Gimbal_State)
    {
        case Gimbal_State_INIT:
            if (!fp_folded) break;
            Init_State = Init_State_READY;
            if (ready) Gimbal_State = Gimbal_State_FOLDED;
            break;

        case Gimbal_State_FOLDED:
            if (unfold && fp_folded && ready) Gimbal_State = Gimbal_State_UNFOLDING;
            break;

        case Gimbal_State_UNFOLDING:
        case Gimbal_State_FOLDING:
            if (!within_motion_range)
            {
                // 运动中暂停，保持当前FP角度
                Fold_Pitch_Hold_Angle = Now_Fold_Pitch_Mechanical_Angle;
                Yaw_Hold_Angle = Now_Yaw_Mechanical_Angle;
                Gimbal_State = Gimbal_State_FOLDING_PREPARE;
            }
            else if (unfold && fp_unfolded && ready) Gimbal_State = Gimbal_State_WORKING;
            else if (!unfold && fp_folded && ready) Gimbal_State = Gimbal_State_FOLDED;
            else Gimbal_State = moving_state;
            break;

        case Gimbal_State_WORKING:
            if (!unfold || !fp_top_held || !pitch_safe)
            {
                // 退出工作态，先保持FP在死点
                Fold_Pitch_Hold_Angle = Fold_Pitch_Max_Angle;
                Yaw_Hold_Angle = Now_Yaw_Mechanical_Angle;
                Gimbal_State = Gimbal_State_FOLDING_PREPARE;
            }
            break;

        case Gimbal_State_FOLDING_PREPARE:
        {
            const bool hold_at_top = Fold_Pitch_Hold_Angle == Fold_Pitch_Max_Angle;
            // 中途暂停仍要求 FP 静止。主动折叠从保持区起步，不重新走展开解锁。
            const bool fp_ready = hold_at_top ? (!unfold && fp_top_held) : fp_still;
            // 规划结束时参考角和速度精确归零，实测到位仍由ready判断
            const bool returned = Yaw_Return_Omega == 0.0f && Pitch_Return_Omega == 0.0f &&
                                  Yaw_Return_Error == 0.0f && Target_Pitch_Mechanical_Angle == 0.0f;
            if (unfold && fp_unfolded && pitch_safe) Gimbal_State = Gimbal_State_WORKING;
            else if (returned && ready && fp_ready) Gimbal_State = moving_state;
            break;
        }
    }

    // 默认FP折叠、Pitch水平、Yaw保持。只有工作态使用上层的Yaw和Pitch目标。
    Struct_Gimbal_Target target = {};
    target.Yaw_Angle = Yaw_Hold_Angle;
    target.Fold_Pitch_Angle = Fold_Pitch_Min_Angle;
    if (Init_State != Init_State_READY) return target;

    if (Gimbal_State == Gimbal_State_WORKING)
    {
        // 刚进入工作态时，将目标角度初始化为当前实际角度
        if (previous_state != Gimbal_State_WORKING)
        {
            Target_Yaw_Mechanical_Angle = Now_Yaw_Mechanical_Angle;
            Target_Pitch_Mechanical_Angle = Now_Pitch_Mechanical_Angle;
        }

        target.Fold_Pitch_Angle = Fold_Pitch_Max_Angle;
        target.Yaw_Angle = Target_Yaw_Mechanical_Angle;
        target.Yaw_Omega = Yaw_Reference_Omega;
        target.Pitch_Angle = fminf(fmaxf(Target_Pitch_Mechanical_Angle, Pitch_Min_Angle), Pitch_Max_Angle);
        target.Pitch_Omega = Pitch_Reference_Omega;
        if (target.Pitch_Angle >= Pitch_Max_Angle && target.Pitch_Omega > 0.0f) target.Pitch_Omega = 0.0f;
        if (target.Pitch_Angle <= Pitch_Min_Angle && target.Pitch_Omega < 0.0f) target.Pitch_Omega = 0.0f;
        return target;
    }

    if (Gimbal_State == Gimbal_State_UNFOLDING) target.Fold_Pitch_Angle = Fold_Pitch_Max_Angle;

    // 折叠准备期间，FP 仍保持在死点时允许大角度回正，避免反馈跳一格就重置回中速度。
    const bool folding_from_top = Gimbal_State == Gimbal_State_FOLDING_PREPARE && !unfold &&
                                  Fold_Pitch_Hold_Angle == Fold_Pitch_Max_Angle && fp_top_held;
    const bool can_return = (fp_unfolded || folding_from_top) ? pitch_safe :
                            (pitch_ready && fabsf(yaw_error) <= Yaw_Fold_Return_Range);
    if (Gimbal_State == Gimbal_State_FOLDING_PREPARE)
    {
        Plan_Return(target, previous_state != Gimbal_State_FOLDING_PREPARE, can_return, yaw_error);
        return target;
    }

    if (can_return)
    {
        Yaw_Hold_Angle = Now_Yaw_Mechanical_Angle;
        target.Yaw_Angle = Now_Yaw_Mechanical_Angle - yaw_error;
    }
    return target;
}

// 折叠准备和收展暂停时，FP保持，Yaw、Pitch从实测姿态平滑回中
void Class_Gimbal::Plan_Return(Struct_Gimbal_Target &target, bool entering, bool can_return, float yaw_error)
{
    constexpr float pitch_acceleration = 2.0f;

    if (entering)
    {
        // 固定最近的Yaw零位，避免经过半圈时回正方向跳变
        Target_Yaw_Mechanical_Angle = Now_Yaw_Mechanical_Angle - yaw_error;
        Yaw_Return_Error = yaw_error;
        Target_Pitch_Mechanical_Angle = Now_Pitch_Mechanical_Angle;
        Yaw_Return_Omega = Now_Yaw_Mechanical_Omega;

        // 若Pitch仍向限位运动，只接入剩余行程能刹住的速度
        const float speed = Now_Pitch_Mechanical_Omega;
        const float room = speed > 0.0f ? Pitch_Max_Angle - Now_Pitch_Mechanical_Angle : Now_Pitch_Mechanical_Angle - Pitch_Min_Angle;
        const float safe_speed = sqrtf(2.0f * pitch_acceleration * fmaxf(room, 0.0f));
        Pitch_Return_Omega = copysignf(fminf(fabsf(speed), safe_speed), speed);
    }

    // Pitch回水平，Yaw只在互锁允许时回正
    target.Fold_Pitch_Angle = Fold_Pitch_Hold_Angle;
    Plan_Angle(Target_Pitch_Mechanical_Angle, Pitch_Return_Omega, 0.0f, 0.8f, pitch_acceleration, Pitch_Min_Angle, Pitch_Max_Angle);
    if (can_return)
    {
        Yaw_Hold_Angle = Now_Yaw_Mechanical_Angle;
        Plan_Angle(Yaw_Return_Error, Yaw_Return_Omega, 0.0f, 1.5f, 3.0f);
    }
    else
    {
        Yaw_Return_Error = Yaw_Hold_Angle - Target_Yaw_Mechanical_Angle;
        Yaw_Return_Omega = 0.0f;
    }

    target.Yaw_Angle = Target_Yaw_Mechanical_Angle + Yaw_Return_Error;
    target.Yaw_Omega = Yaw_Return_Omega;
    target.Pitch_Angle = Target_Pitch_Mechanical_Angle;
    target.Pitch_Omega = Pitch_Return_Omega;
}

// 三轴共用的梯形速度规划。angle和omega保存上一个周期的参考角度和速度。
void Class_Gimbal::Plan_Angle(float &angle, float &omega, float goal, float max_omega, float acceleration, float min_angle, float max_angle)
{
    constexpr float dt = 0.001f;
    const float dv = acceleration * dt;
    const float distance = goal - angle;

    if (fabsf(distance) <= dv * dt && fabsf(omega) <= dv)
    {
        angle = goal;
        omega = 0.0f;
        return;
    }

    // 剩余距离需容纳本拍位移和制动距离，d = v·dt + v²/(2a)
    const float brake_omega = sqrtf(dv * dv + 2.0f * acceleration * fabsf(distance)) - dv;
    const float desired_omega = copysignf(fminf(max_omega, brake_omega), distance);
    omega += fminf(fmaxf(desired_omega - omega, -dv), dv);
    // 接管时如果仍在向限位运动，以机械限位为先
    const float next = angle + omega * dt;
    angle = fminf(fmaxf(next, min_angle), max_angle);
    if (angle != next) omega = 0.0f;
}

// FP先计算，Pitch的四连杆速度补偿需要FP的角度环输出和前馈之和
void Class_Gimbal::Motor_Control(const Struct_Gimbal_Target &target)
{
    const float goal = fminf(fmaxf(target.Fold_Pitch_Angle, Fold_Pitch_Min_Angle), Fold_Pitch_Max_Angle);
    if (Gimbal_State == Gimbal_State_UNFOLDING || Gimbal_State == Gimbal_State_FOLDING)
    {
        Plan_Angle(Target_Fold_Pitch_Mechanical_Angle, Fold_Pitch_Reference_Omega, goal, 2.0f, 4.0f, Fold_Pitch_Min_Angle, Fold_Pitch_Max_Angle);
    }
    else
    {
        // 上电恢复、暂停及到位保持直接使用状态机目标
        Target_Fold_Pitch_Mechanical_Angle = goal;
        Fold_Pitch_Reference_Omega = 0.0f;
    }

    // FP角度环修正跟踪误差，轨迹速度直接用于前馈
    const float fp_ff = Fold_Pitch_Omega_FF_K * Fold_Pitch_Reference_Omega;
    Motor_Fold_Pitch.Set_Control_Method(Motor_DM_Control_Method_ANGLE);
    Motor_Fold_Pitch.Set_Target_Angle(Target_Fold_Pitch_Mechanical_Angle);
    Motor_Fold_Pitch.Set_Feedforward_Omega(fp_ff);
    Motor_Fold_Pitch.TIM_Calculate_PeriodElapsedCallback();

    // Yaw
    Motor_Yaw.Set_Control_Method(Motor_DM_Control_Method_ANGLE);
    Motor_Yaw.Set_Target_Angle(target.Yaw_Angle);
    Motor_Yaw.Set_Feedforward_Omega(Yaw_Omega_FF_K * target.Yaw_Omega);
    Motor_Yaw.TIM_Calculate_PeriodElapsedCallback();

    // 上电恢复时，FP 到达折叠位前保持 Pitch 零电流。
    if (Init_State != Init_State_READY)
    {
        Zero_Current_Control(Motor_Pitch);
        return;
    }

    // 用 FP 速度环给定补偿四连杆耦合。
    const float fp_omega = Motor_Fold_Pitch.Get_Target_Omega() + fp_ff;
    const float coupling_omega = Pitch_Coupling_Jacobian * fp_omega;
    Motor_Pitch.Set_Control_Method(Motor_DM_Control_Method_ANGLE);
    Motor_Pitch.Set_Target_Angle(target.Pitch_Angle - Pitch_Coupling_Angle);
    Motor_Pitch.Set_Feedforward_Omega(Pitch_Omega_FF_K * (target.Pitch_Omega + coupling_omega));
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
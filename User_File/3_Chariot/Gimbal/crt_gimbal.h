/**
 * @file crt_gimbal.h
 * @author WangFongzhuo
 * @brief 三自由度折叠云台
 * @version 1.0
 * @date 2026-12-11
 */

#ifndef CRT_GIMBAL_H
#define CRT_GIMBAL_H

#include "stm32h7xx_hal.h"
#include "dvc_motor_dm.h"
#include <stdint.h>
#include <float.h>

// 云台控制状态
enum Enum_Gimbal_Control_State
{
    Gimbal_Control_State_DISABLE = 0,
    Gimbal_Control_State_NORMAL,
};

// 云台姿态状态
enum Enum_Gimbal_State
{
    Gimbal_State_INIT = 0,          // 上电初始化
    Gimbal_State_FOLDED,            // 完全折叠
    Gimbal_State_UNFOLDING,         // 正在展开
    Gimbal_State_WORKING,           // 正常工作
    Gimbal_State_FOLDING_PREPARE,   // 等待Yaw回正及Pitch回水平
    Gimbal_State_FOLDING,           // 正在折叠
};

// 云台变形指令
enum Enum_Gimbal_Command
{
    Gimbal_Command_FOLD = 0,   // 折叠
    Gimbal_Command_UNFOLD,     // 展开
};

// 云台类
class Class_Gimbal
{
public:
    Class_Motor_DM_4310_V1_2_V4 Motor_Yaw;
    Class_Motor_DM_4310_V1_2_V4 Motor_Pitch;
    Class_Motor_DM_4310P_V4 Motor_Fold_Pitch;

    void Init(FDCAN_HandleTypeDef *yaw_hfdcan, FDCAN_HandleTypeDef *pitch_hfdcan);

    void CAN_RxCpltCallback(FDCAN_HandleTypeDef *hfdcan, uint32_t can_rx_id, uint8_t *data);
    void TIM_100ms_Alive_PeriodElapsedCallback();
    void TIM_1ms_Resolution_PeriodElapsedCallback();
    void TIM_1ms_Control_PeriodElapsedCallback();
    void CAN_Transmit();

    inline Enum_Gimbal_Control_State Get_Gimbal_Control_State() const;
    inline void Set_Gimbal_Control_State(Enum_Gimbal_Control_State state);

    inline Enum_Gimbal_State Get_Gimbal_State() const;

    inline void Set_Gimbal_Command(Enum_Gimbal_Command command);

    inline float Get_Target_Yaw_Mechanical_Angle() const;
    inline float Get_Target_Pitch_Mechanical_Angle() const;
    inline float Get_Target_Fold_Pitch_Mechanical_Angle() const;

    inline void Set_Target_Yaw_Mechanical_Angle(float angle);
    inline void Set_Target_Pitch_Mechanical_Angle(float angle);
    inline void Set_Target_Fold_Pitch_Mechanical_Angle(float angle);

    inline void Set_Yaw_Reference_Omega(float omega);
    inline void Set_Pitch_Reference_Omega(float omega);
    inline void Set_Fold_Pitch_Reference_Omega(float omega);

    inline float Get_Now_Yaw_Mechanical_Angle() const;
    inline float Get_Now_Pitch_Mechanical_Angle() const;
    inline float Get_Now_Fold_Pitch_Mechanical_Angle() const;

    inline float Get_Now_Yaw_Mechanical_Omega() const;
    inline float Get_Now_Pitch_Mechanical_Omega() const;
    inline float Get_Now_Fold_Pitch_Mechanical_Omega() const;

    inline void Set_Yaw_Omega_FF_K(float k);
    inline void Set_Pitch_Omega_FF_K(float k);
    inline void Set_Fold_Pitch_Omega_FF_K(float k);

protected:
    // 初始化阶段独立于六个姿态状态，只记录跨周期需要的信息
    enum Enum_Init_State : uint8_t
    {
        Init_State_WAIT_ENABLE = 0,  // 尚未通过首次姿态检查
        Init_State_RECOVER_FP,       // Yaw保持，Pitch零电流，等待FP到达折叠位
        Init_State_READY,            // FP已恢复，允许Pitch回水平和Yaw回正
        Init_State_LOCKED,           // 禁止再次使能，直至复位
    };

    // 仅用于本周期函数间传参，不在类中保存目标副本
    struct Struct_Gimbal_Target
    {
        float Yaw_Angle;
        float Pitch_Angle;
        float Fold_Pitch_Angle;
        float Yaw_Omega;
        float Pitch_Omega;
    };

    FDCAN_HandleTypeDef *Yaw_CAN_Handle = nullptr;
    FDCAN_HandleTypeDef *Pitch_CAN_Handle = nullptr;

    // 使能状态、上电阶段、姿态状态和收展指令
    Enum_Gimbal_Control_State Gimbal_Control_State = Gimbal_Control_State_DISABLE;
    Enum_Init_State Init_State = Init_State_WAIT_ENABLE;
    Enum_Gimbal_State Gimbal_State = Gimbal_State_INIT;
    Enum_Gimbal_Command Gimbal_Command = Gimbal_Command_FOLD;

    static constexpr int32_t Yaw_Encoder_Offset = -6478;          // 折叠朝向
    static constexpr int32_t Pitch_Encoder_Offset = -3897;        // 死点姿态下Pitch水平
    static constexpr int32_t Fold_Pitch_Encoder_Offset = -965;    // FP死点

    // 角度单位转换
    static constexpr float Deg_To_Rad = 3.141592654f / 180.0f;

    // 上电姿态允许范围
    static constexpr float Init_Yaw_Max_Angle = 10.0f * Deg_To_Rad;
    static constexpr float Init_Fold_Pitch_Min_Angle = -142.0f * Deg_To_Rad;
    static constexpr float Init_Fold_Pitch_Max_Angle = -130.0f * Deg_To_Rad;
    static constexpr int32_t Init_Pitch_Encoder = 2396;
    static constexpr int32_t Init_Pitch_Encoder_Error = 68;

    // FP目标角度限位
    // 先用 -131° 验证过洞，P 保持水平。若高度不足，再评估恢复 -133.24° 并在折叠末段让 P 零电流自然贴合 AP。
    static constexpr float Fold_Pitch_Min_Angle = -131.0f * Deg_To_Rad;
    static constexpr float Fold_Pitch_Max_Angle = 0.0f;

    // FP展开到位判断
    static constexpr float Fold_Pitch_Reach_Error = 0.5f * Deg_To_Rad;
    static constexpr float Fold_Pitch_Reach_Omega = 0.1f;

    // FP未完全展开时，Yaw允许主动回正的范围
    static constexpr float Yaw_Fold_Return_Range = 10.0f * Deg_To_Rad;

    // Yaw回正到位判断
    static constexpr float Yaw_Fold_Reach_Error = 2.0f * Deg_To_Rad;
    static constexpr float Yaw_Fold_Reach_Omega = 0.1f;

    // Pitch正常工作角度限位
    static constexpr float Pitch_Min_Angle = -10.0f * Deg_To_Rad;
    static constexpr float Pitch_Max_Angle = 20.0f * Deg_To_Rad;

    // Pitch水平到位判断
    static constexpr float Pitch_Fold_Reach_Error = 2.0f * Deg_To_Rad;
    static constexpr float Pitch_Fold_Reach_Omega = 0.1f;

    // 四连杆机构几何参数，mm
    static constexpr float Link_AB = 52.169340f;
    static constexpr float Link_BC = 40.000000f;
    static constexpr float Link_CD = 39.867857f;
    static constexpr float Link_AD = 64.820743f;

    // 四连杆机构参考角度，rad
    static constexpr float Fold_Alpha_Offset = -2.199202522f;
    static constexpr float Fold_Beta_Offset = -1.490202059f;

    // 互锁时保存的角度，rad
    float Yaw_Hold_Angle = 0.0f;         // 最近允许回正时的实测角
    float Fold_Pitch_Hold_Angle = 0.0f;  // 工作态退出时为死点，运动中暂停时为暂停点

    // 回中轨迹，速度独立于上层摇杆前馈。Yaw相对本次选定的零位规划。
    float Yaw_Return_Error = 0.0f;
    float Yaw_Return_Omega = 0.0f;
    float Pitch_Return_Omega = 0.0f;

    // 四连杆引起的Pitch耦合角度，rad
    float Pitch_Coupling_Angle = 0.0f;
    // 四连杆运动学雅可比
    float Pitch_Coupling_Jacobian = 0.0f;

    // 三轴速度前馈系数
    float Yaw_Omega_FF_K = 1.15f;
    float Pitch_Omega_FF_K = 1.1f;
    float Fold_Pitch_Omega_FF_K = 1.1f;

    // Pitch重力补偿电流，A
    static constexpr float Pitch_Gravity_FF = 1.0f;

    // 目标机械角度，rad
    float Target_Yaw_Mechanical_Angle = 0.0f;
    float Target_Pitch_Mechanical_Angle = 0.0f;
    float Target_Fold_Pitch_Mechanical_Angle = 0.0f;

    // 角度轨迹参考速度，用于速度前馈，rad/s
    float Yaw_Reference_Omega = 0.0f;
    float Pitch_Reference_Omega = 0.0f;
    float Fold_Pitch_Reference_Omega = 0.0f;

    // 实际机械角度，rad
    float Now_Yaw_Mechanical_Angle = 0.0f;
    float Now_Pitch_Mechanical_Angle = 0.0f;
    float Now_Fold_Pitch_Mechanical_Angle = 0.0f;

    // 实际机械角速度，rad/s
    float Now_Yaw_Mechanical_Omega = 0.0f;
    float Now_Pitch_Mechanical_Omega = 0.0f;
    float Now_Fold_Pitch_Mechanical_Omega = 0.0f;

    // 1ms控制流程
    bool Check_Enable(float yaw_error);
    Struct_Gimbal_Target Update_State_And_Targets(float yaw_error);
    void Plan_Return(Struct_Gimbal_Target &target, bool entering, bool can_return, float yaw_error);
    void Plan_Angle(float &angle, float &omega, float goal, float max_omega, float acceleration,
                    float min_angle = -FLT_MAX, float max_angle = FLT_MAX);
    void Motor_Control(const Struct_Gimbal_Target &target);
};

inline Enum_Gimbal_Control_State Class_Gimbal::Get_Gimbal_Control_State() const { return Gimbal_Control_State; }
inline void Class_Gimbal::Set_Gimbal_Control_State(Enum_Gimbal_Control_State state) { Gimbal_Control_State = state; }
inline Enum_Gimbal_State Class_Gimbal::Get_Gimbal_State() const { return Gimbal_State; }

inline void Class_Gimbal::Set_Gimbal_Command(Enum_Gimbal_Command command) { Gimbal_Command = command; }

inline float Class_Gimbal::Get_Target_Yaw_Mechanical_Angle() const { return Target_Yaw_Mechanical_Angle; }
inline float Class_Gimbal::Get_Target_Pitch_Mechanical_Angle() const { return Target_Pitch_Mechanical_Angle; }
inline float Class_Gimbal::Get_Target_Fold_Pitch_Mechanical_Angle() const { return Target_Fold_Pitch_Mechanical_Angle; }

inline void Class_Gimbal::Set_Target_Yaw_Mechanical_Angle(float angle) { Target_Yaw_Mechanical_Angle = angle; }
inline void Class_Gimbal::Set_Target_Pitch_Mechanical_Angle(float angle) { Target_Pitch_Mechanical_Angle = angle; }
inline void Class_Gimbal::Set_Target_Fold_Pitch_Mechanical_Angle(float angle) { Target_Fold_Pitch_Mechanical_Angle = angle; }

inline void Class_Gimbal::Set_Yaw_Reference_Omega(float omega) { Yaw_Reference_Omega = omega; }
inline void Class_Gimbal::Set_Pitch_Reference_Omega(float omega) { Pitch_Reference_Omega = omega; }
inline void Class_Gimbal::Set_Fold_Pitch_Reference_Omega(float omega) { Fold_Pitch_Reference_Omega = omega; }

inline float Class_Gimbal::Get_Now_Yaw_Mechanical_Angle() const { return Now_Yaw_Mechanical_Angle; }
inline float Class_Gimbal::Get_Now_Pitch_Mechanical_Angle() const { return Now_Pitch_Mechanical_Angle; }
inline float Class_Gimbal::Get_Now_Fold_Pitch_Mechanical_Angle() const { return Now_Fold_Pitch_Mechanical_Angle; }

inline float Class_Gimbal::Get_Now_Yaw_Mechanical_Omega() const { return Now_Yaw_Mechanical_Omega; }
inline float Class_Gimbal::Get_Now_Pitch_Mechanical_Omega() const { return Now_Pitch_Mechanical_Omega; }
inline float Class_Gimbal::Get_Now_Fold_Pitch_Mechanical_Omega() const { return Now_Fold_Pitch_Mechanical_Omega; }

inline void Class_Gimbal::Set_Yaw_Omega_FF_K(float k) { Yaw_Omega_FF_K = k; }
inline void Class_Gimbal::Set_Pitch_Omega_FF_K(float k) { Pitch_Omega_FF_K = k; }
inline void Class_Gimbal::Set_Fold_Pitch_Omega_FF_K(float k) { Fold_Pitch_Omega_FF_K = k; }

#endif /* CRT_GIMBAL_H */
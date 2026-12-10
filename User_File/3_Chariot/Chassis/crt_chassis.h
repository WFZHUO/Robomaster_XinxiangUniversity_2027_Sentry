/**
 * @file crt_chassis.h
 * @author WangFongzhuo
 * @brief 全向底盘
 * @version 2.0
 * @date 2026-12-02
 * @note 底盘坐标系：X向前，Y向左，Z向上
 *       电机顺序（俯视，车头朝上）：
 *       Motor[0] 左前 0x201    Motor[3] 右前 0x204
 *       Motor[1] 左后 0x202    Motor[2] 右后 0x203
 */

#ifndef CRT_CHASSIS_H
#define CRT_CHASSIS_H

#include "stm32h7xx_hal.h"
#include "dvc_motor_dji.h"
#include <stdint.h>

// 底盘控制状态
enum Enum_Chassis_Control_State
{
    Chassis_Control_State_DISABLE = 0,
    Chassis_Control_State_NORMAL,
};

// 全向底盘类
class Class_Chassis
{
public:
    Class_Motor_DJI_M3508 Motor[4];

    void Init(FDCAN_HandleTypeDef *hfdcan, float wheel_radius, float chassis_half_length, float chassis_half_width, float gearbox_rate, float wheel_max_omega);

    void CAN_RxCpltCallback(uint32_t can_rx_id, uint8_t *data);
    void TIM_100ms_Alive_PeriodElapsedCallback();
    void TIM_1ms_Resolution_PeriodElapsedCallback();
    void TIM_1ms_Control_PeriodElapsedCallback();
    void CAN_Transmit();

    inline Enum_Chassis_Control_State Get_Chassis_Control_State() const;
    inline void Set_Chassis_Control_State(Enum_Chassis_Control_State state);

    inline float Get_Target_Velocity_X() const;
    inline float Get_Target_Velocity_Y() const;
    inline float Get_Target_Omega() const;

    inline void Set_Target_Velocity_X(float velocity_x);
    inline void Set_Target_Velocity_Y(float velocity_y);
    inline void Set_Target_Omega(float omega);

    inline float Get_Now_Velocity_X() const;
    inline float Get_Now_Velocity_Y() const;
    inline float Get_Now_Omega() const;

    inline float Get_Wheel_Max_Omega() const;

protected:
    FDCAN_HandleTypeDef *CAN_Handle = nullptr;
    Enum_Chassis_Control_State Chassis_Control_State = Chassis_Control_State_DISABLE;

    // 底盘机械参数
    float Wheel_Radius = 0.0f;          // 车轮半径，m
    float Chassis_Half_Length = 0.0f;    // 底盘半长，m
    float Chassis_Half_Width = 0.0f;     // 底盘半宽，m
    float Gearbox_Rate = 0.0f;   // 总减速比

    static constexpr float Inv_Sqrt_2 = 0.7071067811865476f;

    float Target_Velocity_X = 0.0f;  // m/s
    float Target_Velocity_Y = 0.0f;  // m/s
    float Target_Omega = 0.0f;       // rad/s

    // 实际底盘速度（估计值）
    float Now_Velocity_X = 0.0f;  // m/s
    float Now_Velocity_Y = 0.0f;  // m/s
    float Now_Omega = 0.0f;       // rad/s

    float Target_Wheel_Omega[4] = {};   // rad/s

    // 单轮速度上限, 一般设置为整车负载下单轮电机母线电压下能达到的最高物理上限角速度，rad/s
    float Wheel_Max_Omega = 0.0f;

    void Kinematics_Inverse_Resolution();
    void Kinematics_Forward_Resolution();
};

inline Enum_Chassis_Control_State Class_Chassis::Get_Chassis_Control_State() const { return Chassis_Control_State; }
inline void Class_Chassis::Set_Chassis_Control_State(Enum_Chassis_Control_State state) { Chassis_Control_State = state; }

inline float Class_Chassis::Get_Target_Velocity_X() const { return Target_Velocity_X; }
inline float Class_Chassis::Get_Target_Velocity_Y() const { return Target_Velocity_Y; }
inline float Class_Chassis::Get_Target_Omega() const { return Target_Omega; }

inline void Class_Chassis::Set_Target_Velocity_X(float velocity_x) { Target_Velocity_X = velocity_x; }
inline void Class_Chassis::Set_Target_Velocity_Y(float velocity_y) { Target_Velocity_Y = velocity_y; }
inline void Class_Chassis::Set_Target_Omega(float omega) { Target_Omega = omega; }

inline float Class_Chassis::Get_Now_Velocity_X() const { return Now_Velocity_X; }
inline float Class_Chassis::Get_Now_Velocity_Y() const { return Now_Velocity_Y; }
inline float Class_Chassis::Get_Now_Omega() const { return Now_Omega; }

inline float Class_Chassis::Get_Wheel_Max_Omega() const { return Wheel_Max_Omega; }

#endif /* CRT_CHASSIS_H */
/**
 * @file ita_robot.h
 * @author WangFongzhuo
 * @brief 机器人交互与控制
 * @version 2.0
 * @date 2026-12-02
 */

#ifndef ITA_ROBOT_H
#define ITA_ROBOT_H

#include "dvc_dr16.h"
#include "crt_chassis.h"
#include "crt_gimbal.h"

// 机器人交互类
class Class_Robot
{
public:
    Class_DR16 DR16;
    Class_Chassis Chassis;
    Class_Gimbal Gimbal;

    void Init();
    void TIM_1ms_Calculate_Callback();
    void TIM_2ms_Calculate_Callback();
    void TIM_100ms_Alive_PeriodElapsedCallback();
    void CAN_1ms_Transmit();
    void CAN_2ms_Transmit();

    inline float Get_Chassis_Max_Velocity_X() const;
    inline float Get_Chassis_Max_Velocity_Y() const;
    inline float Get_Chassis_Max_Omega() const;

    inline void Set_Chassis_Max_Velocity_X(float max_velocity_x);
    inline void Set_Chassis_Max_Velocity_Y(float max_velocity_y);
    inline void Set_Chassis_Max_Omega(float max_omega);

protected:
    float Chassis_Max_Velocity_X = 3.5f;  // m/s
    float Chassis_Max_Velocity_Y = 3.5f;  // m/s
    float Chassis_Max_Omega = 8.0f;      // rad/s

    Enum_DR16_Switch_Status Last_Left_Switch = DR16_Switch_Status_UNDEFINED;

    void Chassis_Control();
    void Gimbal_Control();
};

inline float Class_Robot::Get_Chassis_Max_Velocity_X() const { return Chassis_Max_Velocity_X; }
inline float Class_Robot::Get_Chassis_Max_Velocity_Y() const { return Chassis_Max_Velocity_Y; }
inline float Class_Robot::Get_Chassis_Max_Omega() const { return Chassis_Max_Omega; }

inline void Class_Robot::Set_Chassis_Max_Velocity_X(float max_velocity_x) { Chassis_Max_Velocity_X = max_velocity_x; }
inline void Class_Robot::Set_Chassis_Max_Velocity_Y(float max_velocity_y) { Chassis_Max_Velocity_Y = max_velocity_y; }
inline void Class_Robot::Set_Chassis_Max_Omega(float max_omega) { Chassis_Max_Omega = max_omega; }

#endif /* ITA_ROBOT_H */
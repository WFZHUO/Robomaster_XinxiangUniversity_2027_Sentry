
/**
 * @file dvc_motor_dm.h
 * @author WangFongzhuo
 * @brief DM电机一拖四模式的配置与操作
 * @version 1.0
 * @date 2026-12-05
 * @note 4310 v1.1 V2 24V版本的电机刷完对应的一拖四固件, 电机正方向为顺时针为正（正对电机输出轴观察）。
 *       4310 v1.2 V4 24V版本的电机刷完对应的一拖四固件, 电机正方向为逆时针为正（正对电机输出轴观察）。
 *       4310P V4 24V版本的电机刷完对应的一拖四固件, 电机正方向为逆时针为正（正对电机输出轴观察）。
 */

#ifndef DVC_MOTOR_DM_H
#define DVC_MOTOR_DM_H

#include "stm32h7xx_hal.h"
#include "alg_pid.h"
#include <stdint.h>

// 电机在线状态
enum Enum_Motor_DM_Status
{
    Motor_DM_Status_DISABLE = 0,
    Motor_DM_Status_ENABLE,
};

// 达妙电机CAN反馈报文ID
enum Enum_Motor_DM_CAN_RX_ID
{
    Motor_DM_RX_ID_UNDEFINED = 0,
    Motor_DM_RX_ID_0x301 = 0x301,
    Motor_DM_RX_ID_0x302 = 0x302,
    Motor_DM_RX_ID_0x303 = 0x303,
    Motor_DM_RX_ID_0x304 = 0x304,
    Motor_DM_RX_ID_0x305 = 0x305,
    Motor_DM_RX_ID_0x306 = 0x306,
    Motor_DM_RX_ID_0x307 = 0x307,
    Motor_DM_RX_ID_0x308 = 0x308,
};

// 达妙电机CAN发送控制报文ID
enum Enum_Motor_DM_CAN_TX_ID
{
    Motor_DM_TX_ID_UNDEFINED = 0,
    Motor_DM_TX_ID_0x3FE = 0x3FE,
    Motor_DM_TX_ID_0x4FE = 0x4FE,
};

// 电机控制方式
enum Enum_Motor_DM_Control_Method
{
    Motor_DM_Control_Method_CURRENT = 0,
    Motor_DM_Control_Method_OMEGA,
    Motor_DM_Control_Method_ANGLE,
};

// 电机反馈数据
struct Struct_Motor_DM_Rx_Data
{
    float Now_Angle = 0.0f;             // rad
    float Now_Omega = 0.0f;             // rad/s
    float Now_Current = 0.0f;           // A
    float Now_Rotor_Temperature = 0.0f; // °C
    float Now_MOS_Temperature = 0.0f;   // °C , 暂时解释为MOS温度，但是实际上好像不是

    uint16_t Now_Encoder = 0;
    uint16_t Pre_Encoder = 0;
    int64_t Total_Encoder = 0;
    bool Encoder_Init_Flag = false;
};

// 达妙电机公共基类
class Class_Motor_DM
{
public:
    Class_PID PID_Angle;
    Class_PID PID_Omega;

    void CAN_RxCpltCallback(uint8_t *data);
    void TIM_100ms_Alive_PeriodElapsedCallback();
    void TIM_Calculate_PeriodElapsedCallback();

    inline Enum_Motor_DM_Status Get_Status() const;
    inline Enum_Motor_DM_CAN_RX_ID Get_CAN_Rx_ID() const;
    inline Enum_Motor_DM_CAN_TX_ID Get_CAN_Tx_ID() const;

    inline float Get_Current_To_Torque() const;

    inline float Get_Now_Angle() const;
    inline float Get_Now_Omega() const;
    inline float Get_Now_Current() const;
    inline float Get_Now_MOS_Temperature() const;
    inline float Get_Now_Rotor_Temperature() const;
    inline uint16_t Get_Now_Encoder() const;
    inline int64_t Get_Total_Encoder() const;

    inline Enum_Motor_DM_Control_Method Get_Control_Method() const;
    inline void Set_Control_Method(Enum_Motor_DM_Control_Method method);

    inline float Get_Target_Angle() const;
    inline float Get_Target_Omega() const;
    inline float Get_Target_Current() const;
    inline void Set_Target_Angle(float angle);
    inline void Set_Target_Omega(float omega);
    inline void Set_Target_Current(float current);

    inline float Get_Feedforward_Omega() const;
    inline float Get_Feedforward_Current() const;
    inline void Set_Feedforward_Omega(float omega);
    inline void Set_Feedforward_Current(float current);

    inline int16_t Get_CAN_Tx_Current() const;

    inline float Get_External_Angle() const;
    inline float Get_External_Omega() const;
    inline void Set_Now_External_Angle(float angle);
    inline void Set_Now_External_Omega(float omega);

protected:
    Enum_Motor_DM_CAN_RX_ID CAN_Rx_ID = Motor_DM_RX_ID_UNDEFINED;
    Enum_Motor_DM_CAN_TX_ID CAN_Tx_ID = Motor_DM_TX_ID_UNDEFINED;
    uint32_t Flag = 0;
    uint32_t Pre_Flag = 0;
    int16_t CAN_Tx_Current = 0;
    uint8_t *Tx_Data = nullptr;

    Enum_Motor_DM_Status Motor_Status = Motor_DM_Status_DISABLE;
    Struct_Motor_DM_Rx_Data Rx_Data = {};

    int32_t Encoder_Offset = 0;  // 编码器零点偏移量，单位为刻度

    static constexpr int32_t ENCODER_NUM_PER_ROUND = 8192;
    float Current_To_Out = 0.0f;        // 电流到输出的转换系数
    float Max_Current = 0.0f;           // 理论协议最大电流输出值
    float Current_To_Torque = 0.0f;     // 输出轴理论转矩常数，N·m/A

    Enum_Motor_DM_Control_Method Control_Method = Motor_DM_Control_Method_CURRENT;

    float Target_Angle = 0.0f;    // rad
    float Target_Omega = 0.0f;    // rad/s
    float Target_Current = 0.0f;  // A

    float Feedforward_Omega = 0.0f;    // rad/s
    float Feedforward_Current = 0.0f;  // A

    float Now_External_Angle = 0.0f;  // rad
    float Now_External_Omega = 0.0f;  // rad/s
    bool External_Angle_Flag = false;
    bool External_Omega_Flag = false;

    void Init_Common(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DM_CAN_RX_ID can_rx_id, float max_current, float current_to_torque, float current_direction, int32_t encoder_offset);
    void Data_Process(uint8_t *data);
    void PID_Calculate();
};

// 4310 V1.1 V2（24V）
class Class_Motor_DM_4310_V1_1_V2 : public Class_Motor_DM
{
public:
    void Init(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DM_CAN_RX_ID can_rx_id, int32_t encoder_offset = 0);
};

// 4310 V1.2 V4（24V）
class Class_Motor_DM_4310_V1_2_V4 : public Class_Motor_DM
{
public:
    void Init(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DM_CAN_RX_ID can_rx_id, int32_t encoder_offset = 0);
};

// 4310P V4（24V）
class Class_Motor_DM_4310P_V4 : public Class_Motor_DM
{
public:
    void Init(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DM_CAN_RX_ID can_rx_id, int32_t encoder_offset = 0);
};

uint8_t Motor_DM_CAN_Transmit(FDCAN_HandleTypeDef *hfdcan, Enum_Motor_DM_CAN_TX_ID can_tx_id);

inline Enum_Motor_DM_Status Class_Motor_DM::Get_Status() const { return Motor_Status; }
inline Enum_Motor_DM_CAN_RX_ID Class_Motor_DM::Get_CAN_Rx_ID() const { return CAN_Rx_ID; }
inline Enum_Motor_DM_CAN_TX_ID Class_Motor_DM::Get_CAN_Tx_ID() const { return CAN_Tx_ID; }

inline float Class_Motor_DM::Get_Current_To_Torque() const { return Current_To_Torque; }

inline float Class_Motor_DM::Get_Now_Angle() const { return Rx_Data.Now_Angle; }
inline float Class_Motor_DM::Get_Now_Omega() const { return Rx_Data.Now_Omega; }
inline float Class_Motor_DM::Get_Now_Current() const { return Rx_Data.Now_Current; }
inline float Class_Motor_DM::Get_Now_MOS_Temperature() const { return Rx_Data.Now_MOS_Temperature; }
inline float Class_Motor_DM::Get_Now_Rotor_Temperature() const { return Rx_Data.Now_Rotor_Temperature; }
inline uint16_t Class_Motor_DM::Get_Now_Encoder() const { return Rx_Data.Now_Encoder; }
inline int64_t Class_Motor_DM::Get_Total_Encoder() const { return Rx_Data.Total_Encoder; }

inline Enum_Motor_DM_Control_Method Class_Motor_DM::Get_Control_Method() const { return Control_Method; }
inline void Class_Motor_DM::Set_Control_Method(Enum_Motor_DM_Control_Method method) { Control_Method = method; }

inline float Class_Motor_DM::Get_Target_Angle() const { return Target_Angle; }
inline float Class_Motor_DM::Get_Target_Omega() const { return Target_Omega; }
inline float Class_Motor_DM::Get_Target_Current() const { return Target_Current; }
inline void Class_Motor_DM::Set_Target_Angle(float angle) { Target_Angle = angle; }
inline void Class_Motor_DM::Set_Target_Omega(float omega) { Target_Omega = omega; }
inline void Class_Motor_DM::Set_Target_Current(float current) { Target_Current = current; }

inline float Class_Motor_DM::Get_Feedforward_Omega() const { return Feedforward_Omega; }
inline float Class_Motor_DM::Get_Feedforward_Current() const { return Feedforward_Current; }
inline void Class_Motor_DM::Set_Feedforward_Omega(float omega) { Feedforward_Omega = omega; }
inline void Class_Motor_DM::Set_Feedforward_Current(float current) { Feedforward_Current = current; }

inline int16_t Class_Motor_DM::Get_CAN_Tx_Current() const { return CAN_Tx_Current; }

inline float Class_Motor_DM::Get_External_Angle() const { return Now_External_Angle; }
inline float Class_Motor_DM::Get_External_Omega() const { return Now_External_Omega; }

inline void Class_Motor_DM::Set_Now_External_Angle(float angle)
{
    Now_External_Angle = angle;
    External_Angle_Flag = true;
}

inline void Class_Motor_DM::Set_Now_External_Omega(float omega)
{
    Now_External_Omega = omega;
    External_Omega_Flag = true;
}

#endif /* DVC_MOTOR_DM_H */

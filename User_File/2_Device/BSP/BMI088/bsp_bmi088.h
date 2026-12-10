/**
 * @file bsp_bmi088.h
 * @author WangFangzhuo
 * @brief 板载BMI088惯性测量单元
 * @version 1.0
 * @date 2026-12-08
 */

#ifndef BSP_BMI088_H
#define BSP_BMI088_H

#include "alg_pid.h"

#include <atomic>
#include <cstdint>

// BMI088工作状态
enum Enum_BMI088_Status : uint8_t
{
    BMI088_Status_UNINITIALIZED = 0,
    BMI088_Status_INITIALIZING_ATTITUDE,
    BMI088_Status_READY,
    BMI088_Status_SPI_ERROR,
    BMI088_Status_ACCEL_ID_ERROR,
    BMI088_Status_GYRO_ID_ERROR,
    BMI088_Status_CONFIG_ERROR,
    BMI088_Status_HEATING,  // 保留原枚举值, 不再作为姿态解算前置状态
    BMI088_Status_HEATER_ERROR,
    BMI088_Status_ATTITUDE_INIT_ERROR,
};

// BMI088内部传感器类型
enum Enum_BMI088_Die : uint8_t
{
    BMI088_Die_ACCEL = 0,
    BMI088_Die_GYRO,
};

// BMI088数据结构体
struct Struct_BMI088_Data
{
    // 时间信息
    uint64_t Timestamp_us = 0;
    uint32_t Update_Count = 0;
    float Dt_s = 0.0f;

    // 加速度、角速度及陀螺仪零偏
    float Accel[3] = {};        // m/s²
    float Gyro[3] = {};         // rad/s
    float Gyro_Offset[3] = {};  // rad/s

    // 姿态四元数
    float Q[4] = {1.0f, 0.0f, 0.0f, 0.0f};  // w, x, y, z

    // 欧拉角
    float Roll = 0.0f;          // deg
    float Pitch = 0.0f;         // deg
    float Yaw = 0.0f;           // deg
    float Yaw_Total = 0.0f;     // deg

    // 温度
    float Temperature_C = 0.0f;

    // 芯片ID
    uint8_t Accel_ID = 0;
    uint8_t Gyro_ID = 0;
};

// BMI088设备类
class Class_BMI088
{
public:
    // 初始化并完成首次姿态解算, 仅在主程序初始化阶段调用
    bool Init();

    // 更新IMU数据及姿态解算
    bool Update();

    // 获取工作状态
    inline Enum_BMI088_Status Get_Status() const;

    // 获取恒温稳定状态
    inline bool Get_Temperature_Stable() const;

    // 获取IMU数据
    inline const Struct_BMI088_Data &Get_Data() const;

protected:
    // 初始化相关常量
    static constexpr float Gravity = 9.80665f;              // 重力加速度, m/s²
    static constexpr uint16_t Attitude_Init_Samples = 200;     // 初始姿态采样数量
    static constexpr uint32_t Period_us = 1000;             // 采样周期, us
    static constexpr uint32_t Max_Gap_us = 20000;           // 最大有效采样间隔, us

    // 当前MC02板50℃恒温离线静置零偏, rad/s, 2026-12-10
    static constexpr float Gyro_Zero_Offset[3] = {
        0.000605213f, 0.000203076f, -0.001886950f
    };

    // 温控参数
    static constexpr float Target_Temperature = 50.0f;    // 目标温度, ℃
    static constexpr float Heater_PWM_Max = 100.0f;       // 最大CCR, 10%占空比
    static constexpr float Temperature_Tolerance = 0.5f;  // 恒温允许偏差, ℃
    static constexpr uint64_t Temperature_Stable_us = 10000000ULL;
    static constexpr float Temperature_Max = 55.0f;       // 超温保护, ℃

    // 温度PI控制器
    Class_PID PID_Temperature;
    uint64_t Temperature_Stable_Start_us = 0;
    std::atomic<bool> Temperature_Stable{false};

    // 工作状态
    Enum_BMI088_Status Status = BMI088_Status_UNINITIALIZED;

    // IMU数据
    Struct_BMI088_Data Data;

    // SPI接收完成长度
    std::atomic<uint16_t> Rx_Length{0};

    // 初始姿态计算相关变量
    uint16_t Attitude_Init_Count = 0;
    float Accel_Sum[3] = {};

    // 时间戳
    uint64_t Last_Poll_us = 0;
    uint64_t Last_Sample_us = 0;
    uint64_t Last_Temp_us = 0;

    // SPI通信完成回调函数
    static void SPI_Callback(uint8_t *tx, uint8_t *rx, uint16_t tx_len, uint16_t rx_len);

    // SPI数据收发
    bool Transfer(Enum_BMI088_Die die, uint8_t *tx, uint16_t length);

    // 读取寄存器
    bool Read(Enum_BMI088_Die die, uint8_t reg, uint8_t *data, uint16_t length);

    // 写入寄存器
    bool Write(Enum_BMI088_Die die, uint8_t reg, uint8_t value);

    // 配置寄存器并回读验证
    bool Configure(Enum_BMI088_Die die, uint8_t reg, uint8_t value, uint8_t mask = 0xFF);

    // 重置初始姿态采样
    void Reset_Attitude_Init();

    // 计算初始姿态
    bool Init_Attitude(const float accel[3]);
};

// 全局BMI088对象
extern Class_BMI088 BSP_BMI088;

// 获取工作状态
inline Enum_BMI088_Status Class_BMI088::Get_Status() const { return Status; }

// 获取恒温稳定状态
inline bool Class_BMI088::Get_Temperature_Stable() const { return Temperature_Stable.load(std::memory_order_relaxed); }

// 获取IMU数据
inline const Struct_BMI088_Data &Class_BMI088::Get_Data() const { return Data; }

#endif /* BSP_BMI088_H */
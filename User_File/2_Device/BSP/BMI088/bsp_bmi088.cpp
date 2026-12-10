/**
 * @file bsp_bmi088.cpp
 * @author WangFangzhuo
 * @brief 板载BMI088惯性测量单元
 * @version 1.0
 * @date 2026-12-08
 */

#include "bsp_bmi088.h"
#include "stm32h7xx_hal.h"
#include "spi.h"
#include "tim.h"
#include "alg_pid.h"
#include "drv_spi.h"
#include "sys_timestamp.h"
#include "alg_basic.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <cmath>

extern "C"
{
    #include "QuaternionEKF.h"
}

// 全局BMI088对象
Class_BMI088 BSP_BMI088;

// SPI通信完成回调函数
void Class_BMI088::SPI_Callback(uint8_t *tx, uint8_t *rx, uint16_t tx_len, uint16_t rx_len)
{
    BSP_BMI088.Rx_Length.store(rx_len, std::memory_order_release);
}

// SPI数据收发
bool Class_BMI088::Transfer(Enum_BMI088_Die die, uint8_t *tx, uint16_t length)
{
    // 根据传感器类型选择片选引脚
    const uint16_t pin = (die == BMI088_Die_ACCEL) ? GPIO_PIN_0 : GPIO_PIN_3;

    // 清除上一次接收完成标志
    Rx_Length.store(0, std::memory_order_relaxed);

    // 启动SPI DMA全双工通信
    if (SPI_Transmit_Receive_Data(&hspi2, tx, length, GPIOC, pin, GPIO_PIN_RESET) != HAL_OK)
    {
        __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_4, 0);
        Temperature_Stable.store(false, std::memory_order_relaxed);
        Status = BMI088_Status_SPI_ERROR;
        return false;
    }

    // 等待SPI通信完成
    uint32_t start_ms = HAL_GetTick();

    while (Rx_Length.load(std::memory_order_acquire) != length)
    {
        // 通信超时
        if (HAL_GetTick() - start_ms >= 5U)
        {
            __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_4, 0);
            Temperature_Stable.store(false, std::memory_order_relaxed);
            Status = BMI088_Status_SPI_ERROR;
            return false;
        }
    }

    return true;
}

// 读取寄存器
bool Class_BMI088::Read(Enum_BMI088_Die die, uint8_t reg, uint8_t *data, uint16_t length)
{
    // 确定有效接收数据的偏移量
    const uint16_t offset = (die == BMI088_Die_ACCEL) ? 2U : 1U;

    // 构造SPI读取指令
    uint8_t tx[8] = {};
    tx[0] = reg | 0x80U;

    // 防止发送缓冲区越界
    if (length > sizeof(tx) - offset)
    {
        return false;
    }

    // SPI收发
    if (!Transfer(die, tx, offset + length))
    {
        return false;
    }

    // 提取有效数据
    std::memcpy(data, SPI2_Manage_Object.Rx_Buffer + offset, length);

    return true;
}

// 写入寄存器
bool Class_BMI088::Write(Enum_BMI088_Die die, uint8_t reg, uint8_t value)
{
    uint8_t tx[2] = {reg, value};

    if (!Transfer(die, tx, sizeof(tx)))
    {
        return false;
    }

    // 等待寄存器写入生效
    HAL_Delay(2);

    return true;
}

// 配置寄存器并回读验证
bool Class_BMI088::Configure(Enum_BMI088_Die die, uint8_t reg, uint8_t value, uint8_t mask)
{
    uint8_t actual;

    // 写入寄存器并读取实际值
    if (!Write(die, reg, value) || !Read(die, reg, &actual, 1))
    {
        return false;
    }

    // 验证寄存器配置
    if ((actual & mask) != (value & mask))
    {
        Status = BMI088_Status_CONFIG_ERROR;
        return false;
    }

    return true;
}

// BMI088初始化
bool Class_BMI088::Init()
{
    // 避免重复初始化
    if (Status != BMI088_Status_UNINITIALIZED)
    {
        return Status == BMI088_Status_READY;
    }

    // 释放两个传感器的片选
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_0 | GPIO_PIN_3, GPIO_PIN_SET);

    // 初始化SPI管理对象并注册回调
    SPI_Init(&hspi2, SPI_Callback);

    HAL_Delay(80);

    // 加速度计进入SPI通信模式
    if (!Read(BMI088_Die_ACCEL, 0x00, &Data.Accel_ID, 1))
    {
        return false;
    }

    // 加速度计和陀螺仪软件复位
    if (!Write(BMI088_Die_ACCEL, 0x7E, 0xB6) || !Write(BMI088_Die_GYRO, 0x14, 0xB6))
    {
        return false;
    }

    HAL_Delay(80);

    // 复位后重新使加速度计进入SPI模式
    if (!Read(BMI088_Die_ACCEL, 0x00, &Data.Accel_ID, 1) || !Read(BMI088_Die_ACCEL, 0x00, &Data.Accel_ID, 1) || !Read(BMI088_Die_GYRO, 0x00, &Data.Gyro_ID, 1))
    {
        return false;
    }

    // 验证加速度计ID
    if (Data.Accel_ID != 0x1E)
    {
        Status = BMI088_Status_ACCEL_ID_ERROR;
        return false;
    }

    // 验证陀螺仪ID
    if (Data.Gyro_ID != 0x0F)
    {
        Status = BMI088_Status_GYRO_ID_ERROR;
        return false;
    }

    // 启用加速度计并进入正常工作模式
    if (!Configure(BMI088_Die_ACCEL, 0x7D, 0x04) || !Configure(BMI088_Die_ACCEL, 0x7C, 0x00))
    {
        return false;
    }

    HAL_Delay(55);

    // 配置加速度计
    if (!Configure(BMI088_Die_ACCEL, 0x40, 0xAC) || !Configure(BMI088_Die_ACCEL, 0x41, 0x01, 0x03))
    {
        return false;
    }

    // 配置陀螺仪
    if (!Configure(BMI088_Die_GYRO, 0x0F, 0x00, 0x07) || !Configure(BMI088_Die_GYRO, 0x10, 0x81, 0x07) || !Configure(BMI088_Die_GYRO, 0x11, 0x00))
    {
        return false;
    }

    HAL_Delay(35);

    // 初始化温度PI, 输出对应TIM3 CCR4, 周期100ms
    PID_Temperature.Init(10.0f, 1.0f, 0.0f, 0.0f,
                         50.0f, 0.0f, Heater_PWM_Max, 0.1f,
                         0.0f, 0.0f, 0.0f, 5.0f);
    PID_Temperature.Set_Target(Target_Temperature);

    // 启动加热PWM, 初始占空比为0
    __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_4, 0);
    if (HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_4) != HAL_OK)
    {
        Temperature_Stable.store(false, std::memory_order_relaxed);
        Status = BMI088_Status_HEATER_ERROR;
        return false;
    }

    // 加载离线标定的固定陀螺仪零偏
    for (uint8_t i = 0; i < 3; i++)
    {
        Data.Gyro_Offset[i] = Gyro_Zero_Offset[i];
    }

    // 在Init内完成首次姿态解算, 不等待恒温或静止
    Status = BMI088_Status_INITIALIZING_ATTITUDE;
    const uint32_t start_ms = HAL_GetTick();

    while (Status == BMI088_Status_INITIALIZING_ATTITUDE)
    {
        if (Update())
        {
            return true;
        }

        // 仅防止采样或通信异常导致初始化无限等待
        if (HAL_GetTick() - start_ms >= 2000U)
        {
            if (Status == BMI088_Status_INITIALIZING_ATTITUDE)
            {
                Status = BMI088_Status_ATTITUDE_INIT_ERROR;
            }
            break;
        }
    }

    // 初始化失败, 关闭加热
    __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_4, 0);
    HAL_TIM_PWM_Stop(&htim3, TIM_CHANNEL_4);
    Temperature_Stable.store(false, std::memory_order_relaxed);
    return false;
}

// 重置初始姿态采样
void Class_BMI088::Reset_Attitude_Init()
{
    Attitude_Init_Count = 0;

    std::memset(Accel_Sum, 0, sizeof(Accel_Sum));
}

// BMI088初始姿态计算
bool Class_BMI088::Init_Attitude(const float accel[3])
{
    // 累加加速度, 不等待静止, 不重新估计陀螺仪零偏
    for (uint8_t i = 0; i < 3; i++)
    {
        Accel_Sum[i] += accel[i];
    }

    Attitude_Init_Count++;

    // 等待采样完成
    if (Attitude_Init_Count < Attitude_Init_Samples)
    {
        return false;
    }

    // 根据平均加速度方向估计初始姿态半角
    const float half_roll = 0.5f *
        std::atan2(Accel_Sum[1], Accel_Sum[2]);

    const float yz = std::sqrt(Accel_Sum[1] * Accel_Sum[1] +
                               Accel_Sum[2] * Accel_Sum[2]);

    const float half_pitch = 0.5f *
        std::atan2(-Accel_Sum[0], yz);

    // 计算半角的正弦和余弦
    const float cr = std::cos(half_roll);
    const float sr = std::sin(half_roll);
    const float cp = std::cos(half_pitch);
    const float sp = std::sin(half_pitch);

    // 初始化四元数EKF
    IMU_QuaternionEKF_Init(10.0f, 0.001f,
                           10000000.0f, 1.0f, 0.0f);

    // 设置EKF初始姿态
    float *q = QEKF_INS.IMU_QuaternionEKF.xhat_data;

    q[0] = cr * cp;
    q[1] = sr * cp;
    q[2] = cr * sp;
    q[3] = -sr * sp;

    // 初始姿态计算完成, 首次EKF数据更新后再置READY
    return true;
}

// 更新BMI088数据及姿态解算
bool Class_BMI088::Update()
{
    // 判断工作状态
    if (Status != BMI088_Status_INITIALIZING_ATTITUDE &&
        Status != BMI088_Status_READY)
    {
        return false;
    }

    // 控制采样频率
    const uint64_t now = SYS_Timestamp.Get_Current_Timestamp();

    if (now - Last_Poll_us < Period_us)
    {
        return false;
    }

    Last_Poll_us = now;

    // 读取加速度计和陀螺仪原始数据
    uint8_t accel_raw[6];
    uint8_t gyro_raw[6];

    if (!Read(BMI088_Die_ACCEL, 0x12, accel_raw, 6) ||
        !Read(BMI088_Die_GYRO, 0x02, gyro_raw, 6))
    {
        return false;
    }

    // 获取陀螺仪接收完成时间戳
    const uint64_t sample_us = SPI2_Manage_Object.Rx_Timestamp;

    // 每100ms读取一次温度
    if (Last_Temp_us == 0 ||
        now - Last_Temp_us >= 100000U)
    {
        uint8_t raw[2];

        if (!Read(BMI088_Die_ACCEL, 0x22, raw, 2))
        {
            __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_4, 0);
            return false;
        }

        // 解析11位有符号温度数据
        int16_t temperature =
            (static_cast<int16_t>(raw[0]) << 3) |
            (raw[1] >> 5);

        // 符号扩展
        if (temperature >= 1024)
        {
            temperature -= 2048;
        }

        // 转换为摄氏度
        Data.Temperature_C = 23.0f + 0.125f * temperature;

        // 温度异常或超温, 关闭加热并锁定故障状态
        if (Data.Temperature_C < -40.0f || Data.Temperature_C >= Temperature_Max)
        {
            __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_4, 0);
            Temperature_Stable.store(false, std::memory_order_relaxed);
            Status = BMI088_Status_HEATER_ERROR;
            return false;
        }

        // 温度PI计算, 加热电阻只能输出非负功率
        PID_Temperature.Set_Now(Data.Temperature_C);
        PID_Temperature.TIM_Adjust_PeriodElapsedCallback();
        float pwm = PID_Temperature.Get_Out();
        if (!std::isfinite(pwm))
        {
            __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_4, 0);
            Temperature_Stable.store(false, std::memory_order_relaxed);
            Status = BMI088_Status_HEATER_ERROR;
            return false;
        }
        if (pwm < 0.0f)
        {
            pwm = 0.0f;
        }
        __HAL_TIM_SET_COMPARE(&htim3, TIM_CHANNEL_4, static_cast<uint32_t>(pwm));

        // 恒温状态独立于姿态解算, 连续10s处于允许温度范围才置位
        if (std::fabs(Data.Temperature_C - Target_Temperature) > Temperature_Tolerance ||
            (Last_Temp_us != 0 && now - Last_Temp_us > 200000ULL))
        {
            Temperature_Stable_Start_us = 0;
            Temperature_Stable.store(false, std::memory_order_relaxed);
        }
        else if (Temperature_Stable_Start_us == 0)
        {
            Temperature_Stable_Start_us = now;
        }
        else if (now - Temperature_Stable_Start_us >= Temperature_Stable_us)
        {
            Temperature_Stable.store(true, std::memory_order_relaxed);
        }

        Last_Temp_us = now;
    }

    // 解析加速度和角速度
    float accel[3];
    float gyro[3];

    for (uint8_t i = 0; i < 3; i++)
    {
        accel[i] = static_cast<int16_t>((static_cast<uint16_t>(accel_raw[2 * i + 1]) << 8) | accel_raw[2 * i]) * (6.0f * Gravity / 32768.0f);

        gyro[i] = static_cast<int16_t>((static_cast<uint16_t>(gyro_raw[2 * i + 1]) << 8) | gyro_raw[2 * i]) * (2000.0f * BASIC_MATH_DEG_TO_RAD / 32768.0f);
    }

    // 计算相邻两次采样的时间间隔
    const uint64_t elapsed_us = sample_us - Last_Sample_us;

    const bool gap = Last_Sample_us == 0 ||
                     elapsed_us == 0 ||
                     elapsed_us > Max_Gap_us;

    Last_Sample_us = sample_us;

    // 从首次有效采样开始更新传感器数据, 不等待恒温或初始姿态完成
    Data.Timestamp_us = sample_us;
    Data.Dt_s = gap ? 0.0f : static_cast<float>(elapsed_us) * 1.0e-6f;

    // 更新加速度及零偏补偿后的角速度
    for (uint8_t i = 0; i < 3; i++)
    {
        Data.Accel[i] = accel[i];
        Data.Gyro[i] = gyro[i] - Data.Gyro_Offset[i];
    }

    // 跳过异常采样间隔, 初始化期间重新累计样本
    if (gap)
    {
        if (Status == BMI088_Status_INITIALIZING_ATTITUDE)
        {
            Reset_Attitude_Init();
        }
        return false;
    }

    // 计算初始姿态, 不受恒温或静止状态限制
    if (Status == BMI088_Status_INITIALIZING_ATTITUDE && !Init_Attitude(accel))
    {
        return false;
    }

    // 四元数EKF姿态解算
    IMU_QuaternionEKF_Update(
        Data.Gyro[0], Data.Gyro[1], Data.Gyro[2],
        Data.Accel[0], Data.Accel[1], Data.Accel[2],
        Data.Dt_s);

    // 更新姿态四元数
    std::memcpy(Data.Q, QEKF_INS.q, sizeof(Data.Q));

    // 更新欧拉角
    Data.Roll = QEKF_INS.Pitch;
    Data.Pitch = QEKF_INS.Roll;
    Data.Yaw = QEKF_INS.Yaw;
    Data.Yaw_Total = QEKF_INS.YawTotalAngle;

    // 更新计数
    Data.Update_Count++;

    // 首次姿态解算完成后置READY, 后续恒温状态变化不重置EKF
    if (Status == BMI088_Status_INITIALIZING_ATTITUDE)
    {
        Status = BMI088_Status_READY;
    }

    return true;
}
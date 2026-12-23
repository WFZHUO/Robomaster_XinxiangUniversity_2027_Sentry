#ifndef ALG_ANGLE_PLANNER_H
#define ALG_ANGLE_PLANNER_H

#include <float.h>
#include <math.h>

// 每1ms更新调用者的参考角度和角速度，规划器内部不保存速度副本。
// 单位为rad、rad/s、rad/s²。
inline void Plan_Angle_1ms(float &angle, float &omega, float goal, float max_omega, float acceleration,
                           float min_angle = -FLT_MAX, float max_angle = FLT_MAX)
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

    // 本拍位移和制动距离之和不能超过剩余行程。
    const float brake_omega = sqrtf(dv * dv + 2.0f * acceleration * fabsf(distance)) - dv;
    const float desired_omega = copysignf(fminf(max_omega, brake_omega), distance);
    omega += fminf(fmaxf(desired_omega - omega, -dv), dv);

    const float next = angle + omega * dt;
    angle = fminf(fmaxf(next, min_angle), max_angle);
    if (angle != next) omega = 0.0f;
}

#endif

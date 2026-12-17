#pragma once
#include <algorithm>
#include <cmath>

namespace anim {

inline float clamp01(float v) {
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

inline float lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

inline float easeOutCubic(float t) {
    t = clamp01(t);
    float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

inline float easeInOutCubic(float t) {
    t = clamp01(t);
    return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) / 2.0f;
}

// Critically/slightly under-damped spring for Apple-like fluid UI motion
struct SpringFloat {
    float value = 0.0f;
    float target = 0.0f;
    float velocity = 0.0f;
    float stiffness = 320.0f;
    float damping = 28.0f;

    void snap(float v) {
        value = target = v;
        velocity = 0.0f;
    }

    bool step(float dt) {
        if (std::fabs(value - target) < 0.001f && std::fabs(velocity) < 0.01f) {
            value = target;
            velocity = 0.0f;
            return false;
        }
        // Sub-step for numerical stability across 60Hz/120Hz/144Hz
        int sub = (dt > 0.016f) ? 2 : 1;
        float h = dt / static_cast<float>(sub);
        for (int i = 0; i < sub; ++i) {
            float force = (target - value) * stiffness;
            float accel = force - velocity * damping;
            velocity += accel * h;
            value += velocity * h;
        }
        if (std::fabs(value - target) < 0.001f && std::fabs(velocity) < 0.01f) {
            value = target;
            velocity = 0.0f;
            return false;
        }
        return true;
    }

    bool isActive() const {
        return std::fabs(value - target) >= 0.001f || std::fabs(velocity) >= 0.01f;
    }
};

struct SmoothFloat {
    float value = 0.0f;
    float target = 0.0f;
    float speed = 10.0f; // exponential approach rate

    void snap(float v) { value = target = v; }

    bool step(float dt) {
        if (std::fabs(value - target) < 0.001f) {
            value = target;
            return false;
        }
        float alpha = 1.0f - std::exp(-speed * dt);
        value = lerp(value, target, alpha);
        if (std::fabs(value - target) < 0.001f) {
            value = target;
            return false;
        }
        return true;
    }

    bool isActive() const {
        return std::fabs(value - target) >= 0.001f;
    }
};

} // namespace anim

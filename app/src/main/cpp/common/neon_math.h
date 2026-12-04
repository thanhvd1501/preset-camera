#pragma once
#include <algorithm>

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace presetcam {
// Operations on four adjacent red coordinates. The scalar backend uses identical polynomials.
struct Four {
#if defined(__ARM_NEON)
    float32x4_t value;
    Four(float x) : value(vdupq_n_f32(x)) {}
    explicit Four(float32x4_t x) : value(x) {}
    static Four load(const float* x) { return Four(vld1q_f32(x)); }
    void store(float* x) const { vst1q_f32(x,value); }
    friend Four operator+(Four a,Four b) { return Four(vaddq_f32(a.value,b.value)); }
    friend Four operator-(Four a,Four b) { return Four(vsubq_f32(a.value,b.value)); }
    friend Four operator*(Four a,Four b) { return Four(vmulq_f32(a.value,b.value)); }
    Four clipped() const { return Four(vminq_f32(vdupq_n_f32(1),vmaxq_f32(vdupq_n_f32(0),value))); }
#else
    float value[4];
    Four(float x) : value{x,x,x,x} {}
    static Four load(const float* x) {
        Four out(0);
        for (int i=0;i<4;++i) out.value[i]=x[i];
        return out;
    }
    void store(float* x) const { for (int i=0;i<4;++i) x[i]=value[i]; }
    friend Four operator+(Four a,Four b) { for (int i=0;i<4;++i) a.value[i]+=b.value[i]; return a; }
    friend Four operator-(Four a,Four b) { for (int i=0;i<4;++i) a.value[i]-=b.value[i]; return a; }
    friend Four operator*(Four a,Four b) { for (int i=0;i<4;++i) a.value[i]*=b.value[i]; return a; }
    Four clipped() const {
        Four out(0);
        for (int i=0;i<4;++i) out.value[i]=std::clamp(value[i],0.f,1.f);
        return out;
    }
#endif
};
#if defined(__ARM_NEON)
inline constexpr bool hasNeon = true;
inline float sumFour(const float* values) noexcept {
    const auto vector = vld1q_f32(values);
    const auto pair = vpadd_f32(vget_low_f32(vector), vget_high_f32(vector));
    return vget_lane_f32(pair, 0) + vget_lane_f32(pair, 1);
}
#else
inline constexpr bool hasNeon = false;
inline float sumFour(const float* values) noexcept {
    return (values[0] + values[1]) + (values[2] + values[3]);
}
#endif
}  // namespace presetcam

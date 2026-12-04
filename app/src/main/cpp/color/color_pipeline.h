#pragma once
#include "lut.h"

namespace presetcam {
struct Pipeline {
    explicit Pipeline(const LightroomParams&);
    RGB finish(RGB linear) const;
    const LightroomParams& p;
    std::array<CurveTable,4> tables;
    const std::array<float,4097>& oetf;
    std::array<RGB,3> wb{};
    std::array<RGB,4> gradeColor{};
    std::array<float,4> gradeLum{};
    bool hasHsl{}, hasGrade{}, hasCalibration{}, hasTone{};
};
float linearize(float);
} // namespace presetcam

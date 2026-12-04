#pragma once
#include "common/plut_format.h"
#include "parser/lightroom_params.h"
#include <algorithm>
#include <cmath>
#include <span>

namespace presetcam {
struct Lut {
    PlutHeader header{PLUT_MAGIC, PLUT_VERSION, PLUT_LUT_SIZE, 0, 0, .5f, 0, .25f, 0, 0, {}};
    std::array<std::uint8_t, PLUT_PAYLOAD_BYTES> pixels{};
};
static_assert(sizeof(Lut)==PLUT_TOTAL_BYTES && offsetof(Lut,pixels)==64);
constexpr size_t offset(int r,int g,int b) { return ((b*33+g)*33+r)*4; }
inline float unit(float x) { return std::clamp(x,0.f,1.f); }
inline uint8_t quantize(float x) { return static_cast<uint8_t>(unit(x)*255.f+.5f); }
using CurveTable=std::array<float,256>;
CurveTable spline(std::vector<Point> points);
void bake(const LightroomParams&, Lut&);
bool parseCube(std::string_view, std::string& title, Lut&);
} // namespace presetcam

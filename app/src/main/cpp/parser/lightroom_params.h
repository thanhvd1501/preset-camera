#pragma once
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace presetcam {
using RGB = std::array<float, 3>;
using Point = std::array<float, 2>;
struct Grade { float hue{}, sat{}, lum{}; };
struct LightroomParams {
    std::string name;
    float exposure{}, temperature{}, tint{}, incrementalTemperature{}, incrementalTint{};
    float contrast{}, highlights{}, shadows{}, whites{}, blacks{}, vibrance{}, saturation{};
    bool grayscale{};
    std::array<std::vector<Point>, 4> curves; // RGB, R, G, B in 0..255
    std::array<float, 4> parametric{};
    RGB splits{25, 50, 75};
    std::array<float, 8> hue{}, sat{}, lum{}, grayMixer{};
    std::array<Grade, 4> grade{}; // shadow, midtone, highlight, global
    std::array<Grade, 2> splitGrade{};
    std::array<unsigned, 4> gradePresent{}; // explicit modern H/S/L fields
    float blending{50}, balance{}, splitBalance{};
    bool hasBalance{};
    float shadowTint{};
    RGB primaryHue{}, primarySat{};
    float vignette{}, midpoint{50}, grain{}, grainSize{25};
};
bool number(std::string_view, float&);
void assign(LightroomParams&, std::string_view key, std::string_view value);
int curveIndex(std::string_view);
bool parseXmp(std::string_view, LightroomParams&);
bool parseLua(std::string_view, LightroomParams&);
} // namespace presetcam

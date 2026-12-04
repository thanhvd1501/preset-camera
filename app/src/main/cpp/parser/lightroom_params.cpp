#include "lightroom_params.h"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <locale.h>

namespace presetcam {

bool number(std::string_view s, float& value) {
    const auto start = s.find_first_not_of(" \t\r\n");
    if (start == s.npos) return false;
    s = s.substr(start, s.find_last_not_of(" \t\r\n") - start + 1);
    char buf[64]{};
    if (s.size() >= sizeof(buf)) return false;
    std::memcpy(buf, s.data(), s.size());
    char* end{};
    // Use an immutable C numeric locale even when the host selects a decimal comma.
    struct NumericLocale {
#ifdef _WIN32
        _locale_t handle = _create_locale(LC_NUMERIC, "C");
        ~NumericLocale() { if (handle) _free_locale(handle); }
#else
        locale_t handle = newlocale(LC_NUMERIC_MASK, "C", nullptr);
        ~NumericLocale() { if (handle) freelocale(handle); }
#endif
    };
    static const NumericLocale locale;
    if (!locale.handle) return false;
    errno = 0;
#ifdef _WIN32
    const float n = _strtof_l(buf, &end, locale.handle);
#else
    const float n = strtof_l(buf, &end, locale.handle);
#endif
    if (errno || end != buf + s.size() || !std::isfinite(n)) return false;
    value = n;
    return true;
}
int curveIndex(std::string_view key) {
    constexpr std::string_view names[]{"ToneCurvePV2012", "ToneCurvePV2012Red",
        "ToneCurvePV2012Green", "ToneCurvePV2012Blue"};
    for (int i = 0; i < 4; ++i) if (key == names[i]) return i;
    return -1;
}
void assign(LightroomParams& p, std::string_view k, std::string_view s) {
    if (k == "ConvertToGrayscale") {
        p.grayscale = s == "True" || s == "true" || s == "1";
        return;
    }
    float n;
    if (!number(s, n)) return;
    const float signedValue = std::clamp(n, -100.f, 100.f);
    const float percent = std::clamp(n, 0.f, 100.f);
    if (k == "Exposure2012") p.exposure = std::clamp(n, -5.f, 5.f);
    else if (k == "Temperature") p.temperature = n >= 1000 ? std::clamp((n-5500)/45, -100.f, 100.f) : signedValue;
    else if (k == "ColorGradeBalance") { p.balance = signedValue; p.hasBalance = true; }
    else {
        struct Field { std::string_view key; float LightroomParams::*member; bool positive{}; };
        static constexpr Field fields[]{
            {"Tint",&LightroomParams::tint}, {"IncrementalTint",&LightroomParams::incrementalTint},
            {"IncrementalTemperature",&LightroomParams::incrementalTemperature},
            {"Contrast2012",&LightroomParams::contrast}, {"Highlights2012",&LightroomParams::highlights},
            {"Shadows2012",&LightroomParams::shadows}, {"Whites2012",&LightroomParams::whites},
            {"Blacks2012",&LightroomParams::blacks}, {"Vibrance",&LightroomParams::vibrance},
            {"Saturation",&LightroomParams::saturation}, {"ShadowTint",&LightroomParams::shadowTint},
            {"SplitToningBalance",&LightroomParams::splitBalance}, {"ColorGradeBlending",&LightroomParams::blending,true},
            {"PostCropVignetteAmount",&LightroomParams::vignette}, {"PostCropVignetteMidpoint",&LightroomParams::midpoint,true},
            {"GrainAmount",&LightroomParams::grain,true}, {"GrainSize",&LightroomParams::grainSize,true}};
        for (auto f : fields) if (k == f.key) { p.*f.member = f.positive ? percent : signedValue; return; }
        constexpr std::string_view params[]{"ParametricShadows","ParametricDarks","ParametricLights","ParametricHighlights"};
        constexpr std::string_view splits[]{"ParametricShadowSplit","ParametricMidtoneSplit","ParametricHighlightSplit"};
        for (int i=0;i<4;++i) if (k==params[i]) p.parametric[i]=signedValue;
        for (int i=0;i<3;++i) if (k==splits[i]) p.splits[i]=percent;
        constexpr std::string_view colors[]{"Red","Orange","Yellow","Green","Aqua","Blue","Purple","Magenta"};
        for (int i=0;i<8;++i) if (k.ends_with(colors[i])) {
            auto prefix=k.substr(0,k.size()-colors[i].size());
            if (prefix=="HueAdjustment") p.hue[i]=signedValue;
            if (prefix=="SaturationAdjustment") p.sat[i]=signedValue;
            if (prefix=="LuminanceAdjustment") p.lum[i]=signedValue;
            if (prefix=="GrayMixer") p.grayMixer[i]=signedValue;
        }
        constexpr std::string_view primaries[]{"Red","Green","Blue"};
        for (int i=0;i<3;++i) if (k.starts_with(primaries[i])) {
            auto suffix=k.substr(primaries[i].size());
            if (suffix=="Hue") p.primaryHue[i]=signedValue;
            if (suffix=="Saturation") p.primarySat[i]=signedValue;
        }
        constexpr std::string_view zones[]{"Shadow","Midtone","Highlight","Global"};
        constexpr std::string_view grading="ColorGrade", split="SplitToning";
        bool modern=k.starts_with(grading);
        if (!modern && !k.starts_with(split)) return;
        auto part=k.substr(modern ? grading.size() : split.size());
        for (int i=0;i<4;++i) if (part.starts_with(zones[i])) {
            if (!modern && i!=0 && i!=2) return;
            Grade& g=modern ? p.grade[i] : p.splitGrade[i/2];
            auto prop=part.substr(zones[i].size());
            unsigned mask{};
            if (prop=="Hue") { g.hue=std::clamp(n,0.f,360.f); mask=1; }
            if (prop=="Sat" || prop=="Saturation") { g.sat=percent; mask=2; }
            if (prop=="Lum" || prop=="Luminance") { g.lum=signedValue; mask=4; }
            if (modern) p.gradePresent[i]|=mask;
        }
    }
}
} // namespace presetcam

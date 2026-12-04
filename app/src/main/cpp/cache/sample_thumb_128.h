#pragma once

#include <cstdint>

namespace presetcam {
// Four illuminated material patches and a continuous neutral ramp.
struct SampleImage { uint8_t rgb[128*128*3]; };
inline constexpr auto sampleImage=[] {
    SampleImage image{};
    constexpr int patches[][3]={{113,183,244},{71,135,52},{233,177,142},{143,91,71}};
    for (int y=0;y<128;++y) for (int x=0;x<128;++x) {
        int region=(y>=50)*2+(x>=64);
        int light=110+(x%64)*100/63+(y%50)*45/49;
        for (int c=0;c<3;++c) image.rgb[(y*128+x)*3+c]=
            y>=100 ? x*255/127 : patches[region][c]*light/255;
    }
    return image;
}();
inline constexpr auto& sampleThumb=sampleImage.rgb;
}

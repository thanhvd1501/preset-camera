#include "color_pipeline.h"
#include "common/neon_math.h"

namespace presetcam {
namespace {
Four smoothStep(Four x) {
    x=x.clipped();
    return x*x*(3.f-2.f*x);
}
Four adjustRange(Four x,const LightroomParams& p) {
    x=x.clipped();
    if (p.shadows || p.highlights || p.blacks || p.whites) {
        Four shadow=1.f-smoothStep(x*(1.f/.45f));
        Four high=smoothStep((x-.35f)*(1.f/.65f));
        Four adjustment=.0018f*(p.shadows*shadow+p.highlights*high)
                       +.002f*(p.blacks*(1.f-x)+p.whites*x);
        x=(x+4.f*x*(1.f-x)*adjustment).clipped();
    }
    if (p.contrast) x=(x+.018f*p.contrast*(x-.18f)*x*(1.f-x)).clipped();
    return x;
}
}
void bake(const LightroomParams& p,Lut& lut) {
    Pipeline pipeline(p);
    auto& h=lut.header;
    h={PLUT_MAGIC,PLUT_VERSION,PLUT_LUT_SIZE,0,p.vignette*.01f,p.midpoint*.01f,
       p.grain*.01f,p.grainSize*.01f,p.highlights*.002f,p.shadows*.002f,{}};
    if (h.vignetteAmount) h.flags|=PLUT_FLAG_VIGNETTE;
    if (h.grainAmount) h.flags|=PLUT_FLAG_GRAIN;
    if (h.highlightsApprox || h.shadowsApprox) h.flags|=PLUT_FLAG_TONE_APPROX;
    float grid[36];
    for (int i=0;i<36;++i) grid[i]=linearize(std::min(i,32)/32.f);
    for (int b=0;b<33;++b) for (int g=0;g<33;++g) for (int r=0;r<33;r+=4) {
        float linear[3][4];
        for (int c=0;c<3;++c) {
            const auto& row=pipeline.wb[c];
            Four channel=Four::load(grid+r)*row[0]+(grid[g]*row[1]+grid[b]*row[2]);
            adjustRange(channel,p).store(linear[c]);
        }
        for (int lane=0;lane<std::min(4,33-r);++lane) {
            auto rgb=pipeline.finish({linear[0][lane],linear[1][lane],linear[2][lane]});
            auto pos=offset(r+lane,g,b);
            for (int c=0;c<3;++c) lut.pixels[pos+c]=quantize(rgb[c]);
            lut.pixels[pos+3]=255;
        }
    }
}
}

#include "storage.h"
#include "sample_thumb_128.h"
#include <turbojpeg.h>

namespace presetcam {
namespace {
struct Sample { uint32_t base; float t[3]; };
const auto& samples() {
    static const auto positions=[] {
        std::array<Sample,128*128> result;
        for (size_t i=0;i<result.size();++i) {
            int base[3];
            for (int c=0;c<3;++c) {
                float x=sampleThumb[i*3+c]*(32.f/255.f);
                base[c]=std::min(31,int(x));
                result[i].t[c]=x-base[c];
            }
            result[i].base=static_cast<uint32_t>(offset(base[0],base[1],base[2]));
        }
        return result;
    }();
    return positions;
}
}
void applyThumbnailLut(const Lut& lut,ThumbnailRGB& rgb) {
    const auto& positions=samples();
    for (size_t i=0;i<positions.size();++i) {
        const auto& s=positions[i];
        for (int c=0;c<3;++c) {
            auto row=[&](int g,int b) {
                auto p=lut.pixels.data()+s.base+offset(0,g,b)+c;
                return p[0]+(p[4]-p[0])*s.t[0];
            };
            float low=std::lerp(row(0,0),row(1,0),s.t[1]);
            float high=std::lerp(row(0,1),row(1,1),s.t[1]);
            rgb[i*3+c]=uint8_t(std::lerp(low,high,s.t[2])+.5f);
        }
    }
}

bool thumbnail(const Lut& lut,Bytes& jpeg) {
    ThumbnailRGB rgb;
    applyThumbnailLut(lut,rgb);
    tjhandle handle=tj3Init(TJINIT_COMPRESS);
    if (!handle) return false;
    unsigned char* data=nullptr;
    size_t length=0;
    bool ok=tj3Set(handle,TJPARAM_QUALITY,82)==0 && tj3Set(handle,TJPARAM_SUBSAMP,TJSAMP_420)==0 &&
        tj3Compress8(handle,rgb.data(),128,0,128,TJPF_RGB,&data,&length)==0;
    if (ok) jpeg.assign(data,data+length);
    tj3Free(data);
    tj3Destroy(handle);
    return ok;
}
}

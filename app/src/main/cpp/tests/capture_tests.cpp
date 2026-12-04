#include "capture/capture_policy.h"
#include "capture/jpeg.h"
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

using namespace presetcam;
static bool geometry() {
    for (int degrees:{0,90,180,270}) {
        bool swap=degrees%180!=0;
        for (int mode:{0,1,2}) {
            Size out=outputSize(4000,3000,degrees,mode);
            Size expected=mode==1 ? Size{4000,2250} : mode==2 ? Size{3000,3000} : Size{4000,3000};
            if (swap) std::swap(expected.w,expected.h);
            if (out.w!=expected.w || out.h!=expected.h) return false;
        }
    }
    for (Size size:{Size{4000,3000},Size{4097,4111},Size{8192,6144}}) {
        CaptureTilingPolicy policy{size,4096};
        int64_t area=0;
        float bottom=0;
        for (int y=0;y<size.h;) {
            float right=0;
            auto first=policy.at(0,y);
            if (std::abs(first.offsetY-bottom)>1e-6f) return false;
            for (int x=0;x<size.w;) {
                auto t=policy.at(x,y);
                if (t.w<=0 || t.h<=0 || t.w>4096 || t.h>4096 || t.h!=first.h ||
                    std::abs(t.offsetX-right)>1e-6f || t.offsetY!=first.offsetY) return false;
                right=t.offsetX+t.scaleX;
                area+=int64_t(t.w)*t.h;
                x+=t.w;
            }
            if (std::abs(1-right)>1e-6f) return false;
            bottom=first.offsetY+first.scaleY;
            y+=first.h;
        }
        if (area!=int64_t(size.w)*size.h || std::abs(1-bottom)>1e-6f) return false;
    }
    return true;
}
static bool roundTrip(bool strips) {
    constexpr int w=35,h=29,pitch=48*4;
    std::vector<unsigned char> src(pitch*h,255),dst(w*h*4);
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
        auto p=&src[y*pitch+4*x];
        p[0]=p[1]=p[2]=10+6*y+x;
    }
    Jpeg jpeg;
    if (strips) {
        std::unique_ptr<StripEncoder,decltype(&releaseStrips)> enc(beginStrips(w,h,100,true),releaseStrips);
        if (!enc || !writeStrip(enc.get(),src.data(),pitch,11) ||
            !writeStrip(enc.get(),src.data()+11*pitch,pitch,h-11)) return false;
        jpeg.scanlines=true;
        if (!finishStrips(enc.get(),&jpeg.data,&jpeg.length)) return false;
    } else if (!jpeg.compress(src.data(),w,pitch,h,100,true)) return false;
    auto decoder=tjInitDecompress();
    if (!decoder) return false;
    int width=0,height=0,sub=0,color=0;
    bool ok=tjDecompressHeader3(decoder,jpeg.data,jpeg.length,&width,&height,&sub,&color)==0 &&
        width==w && height==h && sub==TJSAMP_444 &&
        tjDecompress2(decoder,jpeg.data,jpeg.length,dst.data(),w,w*4,h,TJPF_RGBX,0)==0;
    tjDestroy(decoder);
    for (int y=0;y<h && ok;++y) for (int x=0;x<w;++x)
        if (std::abs(int(dst[(y*w+x)*4])-int(src[y*pitch+x*4]))>3) return false;
    return ok;
}
int main() {
    if (!geometry()) { std::puts("capture geometry failed"); return 1; }
    if (!roundTrip(false) || !roundTrip(true)) { std::puts("JPEG stride/strip failed"); return 1; }
    return 0;
}

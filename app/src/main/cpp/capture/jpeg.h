#pragma once
#include <turbojpeg.h>
#include <cstdlib>

namespace presetcam {
struct Jpeg {
    unsigned char* data=nullptr;
    unsigned long length=0;
    bool scanlines=false;
    ~Jpeg() { if (scanlines) std::free(data); else tjFree(data); }
    bool compress(const unsigned char* pixels,int width,int pitch,int height,int quality,bool full) {
        tjhandle encoder=tjInitCompress();
        if (!encoder) return false;
        int rc=tjCompress2(encoder,pixels,width,pitch,height,TJPF_RGBX,&data,&length,
                           full ? TJSAMP_444 : TJSAMP_420,quality,TJFLAG_FASTDCT);
        tjDestroy(encoder);
        return rc==0;
    }
};
}
extern "C" {
struct StripEncoder;
StripEncoder* beginStrips(int width,int height,int quality,int full);
int writeStrip(StripEncoder*,unsigned char* pixels,int pitch,int rows);
int finishStrips(StripEncoder*,unsigned char** jpeg,unsigned long* length);
void releaseStrips(StripEncoder*);
}

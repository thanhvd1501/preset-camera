#pragma once
#include <algorithm>
#include <cstdint>

namespace presetcam {
struct Size { int w,h; };
inline Size outputSize(int w,int h,int rotation,int mode) {
    if (rotation%180) std::swap(w,h);
    int a=mode==1 ? 16 : mode==2 ? 1 : 4;
    int b=mode==1 ? 9 : mode==2 ? 1 : 3;
    if (h>w) std::swap(a,b);
    return {std::max(1,int(std::min<int64_t>(w,int64_t(h)*a/b))),
            std::max(1,int(std::min<int64_t>(h,int64_t(w)*b/a)))};
}
struct Tile {
    int x,y,w,h;
    float offsetX,offsetY,scaleX,scaleY;
};
struct CaptureTilingPolicy {
    Size size;
    int limit;
    bool tiled() const { return size.w>limit || size.h>limit; }
    Tile at(int x,int y) const {
        int w=std::min(limit,size.w-x);
        // Limit the native strip to 32 MiB even with a very wide sensor.
        int rows=tiled() ? std::min(limit,std::max(1,(8<<20)/size.w)) : limit;
        int h=std::min(rows,size.h-y);
        return {x,y,w,h,float(x)/size.w,float(y)/size.h,float(w)/size.w,float(h)/size.h};
    }
};
}

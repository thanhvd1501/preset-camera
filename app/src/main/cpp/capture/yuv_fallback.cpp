#include "yuv_fallback.h"
#include <cstring>

namespace presetcam {
namespace {
Size sourcePixel(const CaptureFrame& f,Size out,int x,int y) {
    Size oriented=f.rotation%180 ? Size{f.cropH,f.cropW} : Size{f.cropW,f.cropH};
    if (f.mirror) x=out.w-1-x;
    x+=(oriented.w-out.w)/2;
    y+=(oriented.h-out.h)/2;
    Size point{x,y};
    switch (f.rotation) {
        case 90: point={y,f.cropH-1-x}; break;
        case 180: point={f.cropW-1-x,f.cropH-1-y}; break;
        case 270: point={f.cropW-1-y,x}; break;
    }
    return {point.w+f.cropX,point.h+f.cropY};
}
}
bool uploadPlanes(const CaptureFrame& f,Size out,Tile tile,GLuint program,
                  const GLuint* textures,std::vector<uint8_t>& scratch) {
    Size a=sourcePixel(f,out,tile.x,tile.y);
    Size b=sourcePixel(f,out,tile.x+tile.w-1,tile.y+tile.h-1);
    GLint origins[6]{};
    glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    for (int i=0;i<3;++i) {
        int left=std::min(a.w,b.w),top=std::min(a.h,b.h);
        int right=std::max(a.w,b.w),bottom=std::max(a.h,b.h);
        if (i) {
            // Include neighboring chroma texels for filtering across the tile boundary.
            left=std::max(0,left/2-1);
            top=std::max(0,top/2-1);
            right=std::min((f.width-1)/2,right/2+1);
            bottom=std::min((f.height-1)/2,bottom/2+1);
        }
        int w=right-left+1,h=bottom-top+1;
        const Plane& p=f.planes[i];
        if (!p.bytes || p.row<=0 || p.pixel<=0 ||
            int64_t(right)*p.pixel>=p.row ||
            int64_t(bottom)*p.row+int64_t(right)*p.pixel>=p.capacity) return false;
        origins[2*i]=left;
        origins[2*i+1]=top;
        auto start=p.bytes+int64_t(top)*p.row+int64_t(left)*p.pixel;
        glActiveTexture(GL_TEXTURE0+i);
        glBindTexture(GL_TEXTURE_2D,textures[i]);
        const uint8_t* pixels=start;
        if (p.pixel==1) glPixelStorei(GL_UNPACK_ROW_LENGTH,p.row);
        else {
            scratch.resize(size_t(w)*h);
            for (int y=0;y<h;++y) {
                auto row=start+int64_t(y)*p.row;
                for (int x=0;x<w;++x) scratch[size_t(y)*w+x]=row[int64_t(x)*p.pixel];
            }
            pixels=scratch.data();
            glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
        }
        glTexImage2D(GL_TEXTURE_2D,0,GL_R8,w,h,0,GL_RED,GL_UNSIGNED_BYTE,pixels);
        glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
    }
    glUniform2iv(glGetUniformLocation(program,"uPlaneOrigin[0]"),3,origins);
    // Camera2 JPEG fallback uses full-range BT.601. R8 scratch rows are tightly packed.
    glUniform4f(glGetUniformLocation(program,"uConversion"),0.f,1.f,1.f,0.f);
    return glGetError()==GL_NO_ERROR;
}
}

#include "lut_cache.h"

namespace presetcam {
static void allocateLut(GLuint id) {
    glBindTexture(GL_TEXTURE_3D,id);
    glTexStorage3D(GL_TEXTURE_3D,1,GL_RGBA8,33,33,33);
    for (auto wrap : {GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T,GL_TEXTURE_WRAP_R})
        glTexParameteri(GL_TEXTURE_3D,wrap,GL_CLAMP_TO_EDGE);
    for (auto filter : {GL_TEXTURE_MIN_FILTER,GL_TEXTURE_MAG_FILTER})
        glTexParameteri(GL_TEXTURE_3D,filter,GL_LINEAR);
}

GLuint loadPreviewLut(const std::string& path, PlutHeader& header) {
    GLuint id=0;
    bool ok=mapped(fs::u8path(path),PLUT_TOTAL_BYTES,[&](View bytes) {
        if (!validPlut(bytes,header)) return false;
        glGenTextures(1,&id);
        allocateLut(id);
        glTexSubImage3D(GL_TEXTURE_3D,0,0,0,0,33,33,33,GL_RGBA,GL_UNSIGNED_BYTE,bytes.data()+sizeof(header));
        return glGetError()==GL_NO_ERROR;
    });
    if (!ok) { glDeleteTextures(1,&id); header={}; return 0; }
    return id;
}

bool LutCache::initialize() {
    for (int b=0;b<33;++b) for (int g=0;g<33;++g) for (int r=0;r<33;++r) {
        auto* voxel=&identity_.pixels[offset(r,g,b)];
        voxel[0]=quantize(r/32.f);
        voxel[1]=quantize(g/32.f);
        voxel[2]=quantize(b/32.f);
        voxel[3]=255;
    }
    glGenTextures(ids_.size(),ids_.data());
    for (GLuint id : ids_) allocateLut(id);
    if (glGetError()!=GL_NO_ERROR) return false;
    active_=load("",-1);
    return active_>=0;
}
bool LutCache::upload(int slot,const uint8_t* pixels) {
    glPixelStorei(GL_UNPACK_ALIGNMENT,4);
    glBindTexture(GL_TEXTURE_3D,ids_[slot]);
    glTexSubImage3D(GL_TEXTURE_3D,0,0,0,0,33,33,33,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
    return glGetError()==GL_NO_ERROR;
}
int LutCache::load(const std::string& path,int pinned) {
    if (path.size()>SlotOrder::pathCapacity) return -1;
    int hit=order_.find(path);
    if (hit>=0) return hit;
    int slot=order_.oldest(pinned);
    PlutHeader header=identity_.header;
    bool ok=path.empty() ? upload(slot,identity_.pixels.data()) :
        mapped(fs::u8path(path),PLUT_TOTAL_BYTES,[&](View bytes){
            return validPlut(bytes,header) && upload(slot,bytes.data()+sizeof(header));
        });
    if (!ok) return -1;
    headers_[slot]=header;
    order_.commit(slot,path);
    return slot;
}
void LutCache::select(const std::string& path) {
    int slot=load(path,-1);
    if (slot<0) slot=load("",-1);
    if (slot>=0) active_=slot;
}
void LutCache::prefetch(const std::string& path) {
    if (!path.empty()) load(path,active_);
}
void LutCache::destroy() { glDeleteTextures(ids_.size(),ids_.data()); }
}

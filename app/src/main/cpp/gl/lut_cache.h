#pragma once
#include "gl/renderer_policy.h"
#include "cache/storage.h"
#include <GLES3/gl3.h>

namespace presetcam {
GLuint loadPreviewLut(const std::string& path, PlutHeader& header);
class LutCache {
public:
    bool initialize();
    void select(const std::string& path);
    void prefetch(const std::string& path);
    GLuint texture() const { return ids_[active_]; }
    const PlutHeader& header() const { return headers_[active_]; }
    bool identity() const { return order_.identity(active_); }
    void destroy();
private:
    int load(const std::string& path,int pinned);
    bool upload(int slot,const uint8_t* pixels);
    SlotOrder order_;
    std::array<PlutHeader,SlotOrder::count> headers_{};
    std::array<GLuint,SlotOrder::count> ids_{};
    Lut identity_;
    int active_=0;
};
}

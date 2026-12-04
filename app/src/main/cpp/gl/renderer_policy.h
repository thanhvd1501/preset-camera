#pragma once
#include "common/plut_format.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <span>
#include <string_view>

namespace presetcam {
class SlotOrder {
public:
    static constexpr int count = 16;
    SlotOrder() { for (int i=0; i<count; ++i) order_[i]=i; }
    static constexpr size_t pathCapacity=4096;
    int find(std::string_view path) {
        for (int i=0;i<count;++i) {
            if (occupied_[i] && std::string_view(paths_[i].data(),lengths_[i])==path) {
                touch(i);
                return i;
            }
        }
        return -1;
    }
    int oldest(int pinned=-1) const { return order_[order_[0]==pinned ? 1 : 0]; }
    bool commit(int slot,std::string_view path) {
        if (path.size()>pathCapacity) return false;
        std::copy(path.begin(),path.end(),paths_[slot].begin());
        lengths_[slot]=path.size();
        occupied_[slot]=true;
        touch(slot);
        return true;
    }
    bool identity(int slot) const { return occupied_[slot] && lengths_[slot]==0; }
private:
    std::array<std::array<char,pathCapacity>,count> paths_{};
    std::array<size_t,count> lengths_{};
    std::array<bool,count> occupied_{};
    void touch(int slot) {
        auto it=std::find(order_.begin(),order_.end(),slot);
        if (it!=order_.end()) std::rotate(it,it+1,order_.end());
    }
    std::array<int,count> order_{};
};

struct Crop {
    float x,y;
    float u(float coord) const { return .5f+(coord-.5f)*x; }
    float v(float coord) const { return .5f+(coord-.5f)*y; }
};
inline float targetAspect(int mode,bool portrait) {
    float ratio=mode==2 ? 1.f : mode==1 ? 16.f/9 : 4.f/3;
    return portrait ? 1.f/ratio : ratio;
}
inline Crop centerCrop(float source,float target,bool mirror) {
    return {std::min(1.f,target/source)*(mirror ? -1.f : 1.f),
            std::min(1.f,source/target)};
}
inline bool validPlut(std::span<const uint8_t> bytes, PlutHeader& h) {
    if (bytes.size()!=PLUT_TOTAL_BYTES) return false;
    std::memcpy(&h,bytes.data(),sizeof(h));
    auto bounded=[](float x,float low){return x>=low && x<=1.f;};
    return h.magic==PLUT_MAGIC && h.version==PLUT_VERSION && h.lutSize==PLUT_LUT_SIZE &&
           bounded(h.highlightsApprox,-1) && bounded(h.shadowsApprox,-1) &&
           bounded(h.vignetteAmount,-1) && bounded(h.vignetteMidpoint,0) &&
           bounded(h.grainAmount,0) && bounded(h.grainSize,0);
}
inline uint64_t shaderKey(std::string_view vertex,std::string_view fragment,std::string_view vendor,
                          std::string_view renderer,std::string_view version,uint32_t format) {
    uint64_t hash=14695981039346656037ull;
    auto byte=[&](uint8_t value){ hash=(hash^value)*1099511628211ull; };
    for (auto field : {vertex,fragment,vendor,renderer,version}) {
        for (unsigned char c : field) byte(c);
        byte(0);
    }
    for (unsigned shift=0; shift<32; shift+=8) byte(uint8_t(format>>shift));
    return hash;
}
}

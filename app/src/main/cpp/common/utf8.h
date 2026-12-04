#pragma once
#include <cstdint>
#include <string_view>

namespace presetcam {
inline bool validText(std::string_view s) {
    while (!s.empty()) {
        unsigned first=uint8_t(s.front()); s.remove_prefix(1);
        if (!first) return false;
        if (first<128) continue;
        unsigned count=first<224 ? 1 : first<240 ? 2 : 3;
        if (first<194 || first>244 || s.size()<count) return false;
        unsigned code=first & (0x7f>>(count+1));
        for (unsigned i=0;i<count;++i) {
            unsigned next=uint8_t(s[i]);
            if ((next&0xc0)!=0x80) return false;
            code=(code<<6)|(next&63);
        }
        if ((count==2 && code<2048) || (count==3 && code<65536) ||
            (code>=0xd800 && code<=0xdfff) || code>0x10ffff) return false;
        s.remove_prefix(count);
    }
    return true;
}
}

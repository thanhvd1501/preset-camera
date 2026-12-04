#include "color/lut.h"
#include <charconv>

namespace presetcam {
namespace {
std::string_view word(std::string_view& line) {
    auto start=line.find_first_not_of(" \t\r");
    if (start==line.npos) { line={}; return {}; }
    line.remove_prefix(start);
    auto end=line.find_first_of(" \t\r");
    auto token=line.substr(0,end);
    line.remove_prefix(token.size());
    return token;
}
bool triple(std::string_view first,std::string_view line,RGB& out) {
    return number(first,out[0]) && number(word(line),out[1]) &&
           number(word(line),out[2]) && word(line).empty();
}
}
bool parseCube(std::string_view bytes,std::string& title,Lut& out) {
    if (bytes.starts_with("\xef\xbb\xbf")) bytes.remove_prefix(3);
    RGB low{},high{1,1,1};
    int n=0;
    std::vector<RGB> rows;
    std::string label;
    while (!bytes.empty()) {
        auto end=bytes.find('\n');
        auto line=bytes.substr(0,end);
        bytes.remove_prefix(end==bytes.npos ? bytes.size() : end+1);
        line=line.substr(0,line.find('#'));
        auto key=word(line);
        if (key.empty()) continue;
        if (key=="TITLE") {
            auto a=line.find('"'), b=line.rfind('"');
            if (a!=line.npos && b>a) label=line.substr(a+1,b-a-1);
        } else if (key=="LUT_3D_SIZE") {
            if (n) return false;
            auto token=word(line);
            if (token.empty()) return false;
            auto result=std::from_chars(token.data(),token.data()+token.size(),n);
            if (result.ec!=std::errc{} || result.ptr!=token.data()+token.size() ||
                n<2 || n>256 || !word(line).empty()) return false;
        } else if (key=="DOMAIN_MIN" || key=="DOMAIN_MAX") {
            auto first=word(line);
            if (!triple(first,line,key=="DOMAIN_MIN" ? low : high)) return false;
        } else {
            RGB row;
            if (!n || rows.size()>=size_t(n)*n*n || !triple(key,line,row)) return false;
            rows.push_back(row);
        }
    }
    if (!n || rows.size()!=size_t(n)*n*n) return false;
    for (int c=0;c<3;++c) if (low[c]>=high[c]) return false;
    out.header=Lut{}.header;
    for (int b=0;b<33;++b) for (int g=0;g<33;++g) for (int r=0;r<33;++r) {
        int grid[]{r,g,b}, base[3];
        float t[3];
        for (int c=0;c<3;++c) {
            double u=(grid[c]/32.0-low[c])/(double(high[c])-low[c]);
            float pos=static_cast<float>(std::clamp(u,0.0,1.0)*(n-1));
            base[c]=std::min(int(pos),n-2);
            t[c]=pos-base[c];
        }
        auto dst=offset(r,g,b);
        for (int c=0;c<3;++c) {
            float plane[2];
            for (int z=0;z<2;++z) {
                auto i=((base[2]+z)*n+base[1])*n+base[0];
                plane[z]=std::lerp(std::lerp(rows[i][c],rows[i+1][c],t[0]),
                                   std::lerp(rows[i+n][c],rows[i+n+1][c],t[0]),t[1]);
            }
            out.pixels[dst+c]=quantize(std::lerp(plane[0],plane[1],t[2]));
        }
        out.pixels[dst+3]=255;
    }
    title=std::move(label);
    return true;
}
}

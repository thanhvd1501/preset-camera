#pragma once
#include "color/lut.h"
#include <filesystem>
#include <functional>

namespace presetcam {
namespace fs=std::filesystem;
using Bytes=std::vector<uint8_t>;
using View=std::span<const uint8_t>;
inline std::string utf8(const fs::path& p) {
    auto bytes=p.u8string();
    return {bytes.begin(),bytes.end()};
}
constexpr size_t indexLimit=64u<<20;
bool atomicWrite(const fs::path&, View);
bool mapped(const fs::path&,size_t limit,const std::function<bool(View)>&);
using ThumbnailRGB=std::array<uint8_t,128*128*3>;
void applyThumbnailLut(const Lut&, ThumbnailRGB&);
bool thumbnail(const Lut&, Bytes& jpeg);
struct Record {
    uint64_t id{};
    uint32_t flags{};
    int32_t order{};
    std::string name,collection,plut,thumb;
};
bool listIndex(const fs::path&,std::vector<Record>&);
bool readIndex(const fs::path&,Bytes&);
bool writeIndex(const fs::path&,View);
bool storePreset(const fs::path& directory,const Lut&,View jpeg,Record&);
enum class Edit { rename,favorite,hidden,remove };
bool renameCollection(const fs::path& index,std::string_view collection,std::string_view name);
bool editPreset(const fs::path& index,uint64_t id,Edit,std::string_view name={},bool enabled=false);
}

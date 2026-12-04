#pragma once
#include "cache/storage.h"

namespace presetcam {
constexpr size_t presetLimit=64u<<20;
using Progress=std::function<void(int,int)>;
struct Document {
    int fd; // Borrowed until the synchronous batch returns.
    std::string name, collection;
};
int importDocuments(std::span<const Document>,const fs::path& output,const Progress& = {});
bool importBytes(std::string_view file,std::string_view collection,std::string_view data,
                 const fs::path& output,Record& result);
int importPaths(const std::vector<fs::path>& paths,const fs::path& output,const Progress& = {});
int importZipFd(int fd,std::string_view collection,const fs::path& output,const Progress& = {});
}

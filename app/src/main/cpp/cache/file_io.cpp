#include "storage.h"
#include <cstdio>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <io.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace presetcam {
bool mapped(const fs::path& path,size_t limit,const std::function<bool(View)>& visit) {
#ifdef _WIN32
    HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,
                            nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER length{};
    HANDLE mapping=nullptr;
    if (GetFileSizeEx(file,&length) && length.QuadPart>0 && uint64_t(length.QuadPart)<=limit)
        mapping=CreateFileMappingW(file,nullptr,PAGE_READONLY,0,0,nullptr);
    CloseHandle(file);
    if (!mapping) return false;
    auto ptr=static_cast<const uint8_t*>(MapViewOfFile(mapping,FILE_MAP_READ,0,0,0));
    CloseHandle(mapping);
    if (!ptr) return false;
    bool ok=visit({ptr,size_t(length.QuadPart)});
    UnmapViewOfFile(ptr);
#else
    int fd=open(path.c_str(),O_RDONLY|O_CLOEXEC);
    if (fd<0) return false;
    struct stat st{};
    void* ptr=MAP_FAILED;
    if (fstat(fd,&st)==0 && S_ISREG(st.st_mode) && st.st_size>0 && uint64_t(st.st_size)<=limit)
        ptr=mmap(nullptr,st.st_size,PROT_READ,MAP_PRIVATE,fd,0);
    close(fd);
    if (ptr==MAP_FAILED) return false;
    bool ok=visit({static_cast<const uint8_t*>(ptr),size_t(st.st_size)});
    munmap(ptr,st.st_size);
#endif
    return ok;
}
// All writers of a destination are serialized by the index store.
bool atomicWrite(const fs::path& path,View bytes) {
    auto tmp=path; tmp+=".tmp";
#ifdef _WIN32
    FILE* file=_wfopen(tmp.c_str(),L"wb");
#else
    FILE* file=std::fopen(tmp.c_str(),"wb");
#endif
    if (!file) return false;
    bool ok=std::fwrite(bytes.data(),1,bytes.size(),file)==bytes.size() && std::fflush(file)==0;
#ifdef _WIN32
    if (ok) ok=_commit(_fileno(file))==0;
#else
    if (ok) ok=fsync(fileno(file))==0;
#endif
    if (std::fclose(file)!=0) ok=false;
#ifdef _WIN32
    if (ok) ok=MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
#else
    if (ok) ok=::rename(tmp.c_str(),path.c_str())==0;
#endif
    if (!ok) { std::error_code ec; fs::remove(tmp,ec); }
    return ok;
}
}

#include "batch_importer.h"
#include "common/thread_pool.h"
#include "common/utf8.h"
#include <miniz.h>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <memory>
#ifdef _WIN32
#include <io.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace presetcam {
namespace {
std::string extension(const fs::path& p) {
    auto ext=utf8(p.extension());
    for (char& c:ext) if (c>='A' && c<='Z') c+=32;
    return ext;
}
bool supported(std::string_view ext) { return ext==".cube" || ext==".xmp" || ext==".lrtemplate"; }
bool skip(const fs::path& p) {
    for (const auto& component:p) {
        auto part=utf8(component);
        if ((!part.empty() && part.front()=='.' && part!=".") || part=="__MACOSX") return true;
    }
    return false;
}
struct Archive {
    mz_zip_archive zip{};
    FILE* stream{};
    bool ready{};
    std::mutex mutex;
#ifndef _WIN32
    int borrowed=-1;
    Bytes streamBytes; // SAF providers can return a non-seekable pipe.
    static size_t readAt(void* opaque,mz_uint64 offset,void* dst,size_t n) {
        auto* a=static_cast<Archive*>(opaque);
        ssize_t got;
        do { got=pread(a->borrowed,dst,n,static_cast<off_t>(offset)); } while (got<0 && errno==EINTR);
        return got<0 ? 0 : size_t(got);
    }
#endif
    bool openFd(int fd) {
#ifdef _WIN32
        int owned=_dup(fd);
        if (owned<0) return false;
        stream=_fdopen(owned,"rb");
        if (!stream) { _close(owned); return false; }
        ready=_fseeki64(stream,0,SEEK_SET)==0 && mz_zip_reader_init_cfile(&zip,stream,0,0);
#else
        struct stat st{};
        if (fstat(fd,&st)!=0) return false;
        if (S_ISREG(st.st_mode) && st.st_size>0) {
            borrowed=fd;
            zip.m_pRead=Archive::readAt;
            zip.m_pIO_opaque=this;
            ready=mz_zip_reader_init(&zip,st.st_size,0);
        } else {
            uint8_t chunk[16384];
            for (;;) {
                auto got=read(fd,chunk,sizeof(chunk));
                if (got<0 && errno==EINTR) continue;
                if (got<0 || streamBytes.size()+size_t(got)>(128u<<20)) return false;
                if (!got) break;
                streamBytes.insert(streamBytes.end(),chunk,chunk+got);
            }
            if (streamBytes.empty()) return false;
            ready=mz_zip_reader_init_mem(&zip,streamBytes.data(),streamBytes.size(),0);
        }
#endif
        return ready;
    }
    bool openPath(const fs::path& p) {
#ifdef _WIN32
        stream=_wfopen(p.c_str(),L"rb");
#else
        stream=std::fopen(p.c_str(),"rb");
#endif
        ready=stream && mz_zip_reader_init_cfile(&zip,stream,0,0);
        return ready;
    }
    ~Archive() {
        if (ready) mz_zip_reader_end(&zip);
        if (stream) std::fclose(stream);
    }
};
struct Job {
    fs::path path;
    std::string collection;
    std::shared_ptr<Archive> archive;
    mz_uint index{};
    int fd=-1;
};
bool addArchive(std::shared_ptr<Archive> a,std::string_view collection,std::vector<Job>& jobs) {
    auto count=mz_zip_reader_get_num_files(&a->zip);
    if (count>100000) return false;
    for (mz_uint i=0;i<count;++i) {
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&a->zip,i,&st)) return false;
        if (st.m_is_directory || st.m_is_encrypted || !st.m_is_supported ||
            !st.m_uncomp_size || st.m_uncomp_size>presetLimit) continue;
        auto len=mz_zip_reader_get_filename(&a->zip,i,nullptr,0);
        if (len<2 || len>4096) continue;
        std::string name(len,'\0');
        if (mz_zip_reader_get_filename(&a->zip,i,name.data(),len)!=len) continue;
        name.resize(len-1);
        std::replace(name.begin(),name.end(),'\\','/');
        if (!validText(name)) continue;
        auto path=fs::u8path(name);
        if (path.is_absolute() || skip(path) || !supported(extension(path))) continue;
        jobs.push_back({std::move(path),std::string(collection),a,i});
    }
    return true;
}
// Read one SAF document per worker. Regular POSIX files use positional reads;
// a pipe is consumed from its current position. The caller keeps the descriptor.
bool readPresetFd(int fd, Bytes& data) {
#ifndef _WIN32
    struct stat st{};
    if (fstat(fd,&st)!=0) return false;
    bool positional=S_ISREG(st.st_mode);
    if (positional && st.st_size>0) {
        if (uint64_t(st.st_size)>presetLimit) return false;
        data.reserve(size_t(st.st_size));
    }
#endif
    uint8_t chunk[16384];
    for (;;) {
#ifdef _WIN32
        auto got=_read(fd,chunk,sizeof(chunk));
#else
        auto got=positional ? pread(fd,chunk,sizeof(chunk),static_cast<off_t>(data.size()))
                            : read(fd,chunk,sizeof(chunk));
#endif
        if (got<0 && errno==EINTR) continue;
        if (got<0 || size_t(got)>presetLimit-data.size()) return false;
        if (!got) return !data.empty();
        data.insert(data.end(),chunk,chunk+got);
    }
}
bool runJob(const Job& j,const fs::path& output) {
    Record record;
    auto name=utf8(j.path.filename());
    if (j.fd>=0) {
        Bytes data;
        if (!readPresetFd(j.fd,data)) return false;
        return importBytes(name,j.collection,{reinterpret_cast<const char*>(data.data()),data.size()},output,record);
    }
    if (!j.archive)
        return mapped(j.path,presetLimit,[&](View v){
            return importBytes(name,j.collection,{reinterpret_cast<const char*>(v.data()),v.size()},output,record);
        });
    Bytes data;
    {
        std::lock_guard lock(j.archive->mutex);
        auto* zip=&j.archive->zip;
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(zip,j.index,&st)) return false;
        data.resize(size_t(st.m_uncomp_size));
        if (!mz_zip_reader_extract_to_mem(zip,j.index,data.data(),data.size(),0)) return false;
    }
    return importBytes(name,j.collection,{reinterpret_cast<const char*>(data.data()),data.size()},output,record);
}
int run(const std::vector<Job>& jobs,const fs::path& output,const Progress& progress) {
    if (jobs.empty()) return 0;
    if (jobs.size()>INT32_MAX) return -1;
    int total=int(jobs.size()),done=0;
    std::atomic<size_t> next{};
    std::atomic<int> success{};
    std::mutex mutex;
    std::condition_variable changed;
    auto workers=std::min<unsigned>(total,std::clamp(std::thread::hardware_concurrency(),1u,8u));
    ThreadPool pool(workers);
    for (unsigned i=0;i<workers;++i) pool.submit([&] {
        for (;;) {
            auto index=next.fetch_add(1);
            if (index>=jobs.size()) return;
            if (runJob(jobs[index],output)) ++success;
            { std::lock_guard lock(mutex); ++done; }
            changed.notify_one();
        }
    });
    for (int reported=0;reported<total;) {
        std::unique_lock lock(mutex);
        changed.wait(lock,[&]{return done>reported;});
        int observed=done;
        lock.unlock();
        while (reported<observed) { ++reported; if (progress) progress(reported,total); }
    }
    return success.load();
}
}
bool importBytes(std::string_view file,std::string_view collection,std::string_view data,
                 const fs::path& output,Record& result) {
    if (data.empty() || data.size()>presetLimit || output.empty() ||
        !validText(file) || !validText(collection)) return false;
    auto path=fs::u8path(file);
    auto ext=extension(path);
    Lut lut;
    Record r;
    if (ext==".cube") {
        if (!parseCube(data,r.name,lut)) return false;
    } else {
        LightroomParams p;
        if (ext==".xmp") { if (!parseXmp(data,p)) return false; }
        else if (ext==".lrtemplate") { if (!parseLua(data,p)) return false; }
        else return false;
        bake(p,lut);
        r.name=std::move(p.name);
    }
    if (r.name.empty()) r.name=utf8(path.stem());
    r.collection=collection;
    Bytes jpeg;
    if (!thumbnail(lut,jpeg) || !storePreset(output,lut,jpeg,r)) return false;
    result=std::move(r);
    return true;
}
int importPaths(const std::vector<fs::path>& paths,const fs::path& output,const Progress& progress) {
    std::vector<Job> jobs;
    auto add=[&](const fs::path& p) {
        auto ext=extension(p);
        if (supported(ext)) jobs.push_back({p,utf8(p.parent_path().filename()),{},0});
        if (ext==".zip") {
            auto a=std::make_shared<Archive>();
            return a->openPath(p) && addArchive(a,utf8(p.stem()),jobs);
        }
        return true;
    };
    for (const auto& input:paths) {
        std::error_code ec;
        auto p=fs::absolute(input,ec).lexically_normal();
        if (ec) return -1;
        if (skip(p)) continue;
        auto status=fs::symlink_status(p,ec);
        if (ec) return -1;
        if (fs::is_regular_file(status)) { if (!add(p)) return -1; }
        if (!fs::is_directory(status)) continue;
        fs::recursive_directory_iterator it(p,fs::directory_options::skip_permission_denied,ec),end;
        while (!ec && it!=end) {
            if (skip(it->path().filename())) it.disable_recursion_pending();
            else if (fs::is_regular_file(it->symlink_status(ec)) && !add(it->path())) return -1;
            if (ec) return -1;
            it.increment(ec);
        }
        if (ec) return -1;
    }
    return run(jobs,output,progress);
}
int importZipFd(int fd,std::string_view collection,const fs::path& output,const Progress& progress) {
    if (fd<0) return -1;
    auto archive=std::make_shared<Archive>();
    std::vector<Job> jobs;
    if (!archive->openFd(fd) || !addArchive(archive,collection,jobs)) return -1;
    return run(jobs,output,progress);
}

int importDocuments(std::span<const Document> documents,const fs::path& output,const Progress& progress) {
    std::vector<Job> jobs;
    for (const auto& doc:documents) {
        if (doc.fd<0 || doc.name.empty() || !validText(doc.name) || !validText(doc.collection)) return -1;
        auto name=fs::u8path(doc.name);
        if (name!=name.filename() || skip(name)) continue;
        auto ext=extension(name);
        if (ext==".zip") {
            auto archive=std::make_shared<Archive>();
            if (!archive->openFd(doc.fd) || !addArchive(archive,doc.collection,jobs)) return -1;
        } else if (supported(ext)) {
            jobs.push_back({std::move(name),doc.collection,{},0,doc.fd});
        }
    }
    return run(jobs,output,progress);
}
}

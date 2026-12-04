#include "storage.h"
#include "common/utf8.h"
#include <chrono>
#include <cstring>

#include <mutex>
#include <algorithm>
#include <unordered_set>

namespace presetcam {
namespace {
std::mutex indexMutex;

template<class T> void append(Bytes& bytes,T n) {
    auto ptr=reinterpret_cast<const uint8_t*>(&n);
    bytes.insert(bytes.end(),ptr,ptr+sizeof(n));
}
template<class T> T take(View& bytes) {
    T n;
    std::memcpy(&n,bytes.data(),sizeof(n));
    bytes=bytes.subspan(sizeof(n));
    return n;
}

bool decode(View bytes,std::vector<Record>* out) {
    if (bytes.size()<pidx::headerBytes || take<uint32_t>(bytes)!=pidx::magic ||
        take<uint16_t>(bytes)!=pidx::version) return false;
    auto count=take<uint32_t>(bytes);
    if (take<uint32_t>(bytes) || take<uint16_t>(bytes) || count>bytes.size()/pidx::recordPrefixBytes) return false;
    std::unordered_set<uint64_t> ids;
    std::vector<Record> records;
    for (uint32_t i=0;i<count;++i) {
        if (bytes.size()<pidx::recordPrefixBytes) return false;
        Record r;
        r.id=take<uint64_t>(bytes); r.flags=take<uint32_t>(bytes); r.order=take<int32_t>(bytes);
        if (!ids.insert(r.id).second || (r.flags & ~(pidx::favorite | pidx::hidden))) return false;
        uint16_t lengths[4];
        for (auto& len:lengths) len=take<uint16_t>(bytes);
        std::string* fields[]{&r.name,&r.collection,&r.plut,&r.thumb};
        for (int j=0;j<4;++j) {
            if (lengths[j]>bytes.size()) return false;
            std::string_view s(reinterpret_cast<const char*>(bytes.data()),lengths[j]);
            if (!validText(s)) return false;
            if (out) fields[j]->assign(s);
            bytes=bytes.subspan(lengths[j]);
        }
        if (out) records.push_back(std::move(r));
    }
    if (!bytes.empty()) return false;
    if (out) *out=std::move(records);
    return true;
}
bool save(const fs::path& path,const std::vector<Record>& records) {
    Bytes bytes;
    append(bytes,pidx::magic); append(bytes,pidx::version); append(bytes,uint32_t(records.size()));
    bytes.resize(pidx::headerBytes,0);
    for (const auto& r:records) {
        append(bytes,r.id); append(bytes,r.flags); append(bytes,r.order);
        const std::string* fields[]{&r.name,&r.collection,&r.plut,&r.thumb};
        for (auto s:fields) {
            if (s->size()>65535 || !validText(*s)) return false;
            append(bytes,uint16_t(s->size()));
        }
        for (auto s:fields) bytes.insert(bytes.end(),s->begin(),s->end());
        if (bytes.size()>indexLimit) return false;
    }
    return atomicWrite(path,bytes);
}
bool eraseFile(const fs::path& path) {
    std::error_code ec;
    fs::remove(path,ec);
    return !ec;
}
bool listIndexLocked(const fs::path& path,std::vector<Record>& records) {
    return mapped(path,indexLimit,[&](View v){return decode(v,&records);});
}
}
bool listIndex(const fs::path& path,std::vector<Record>& records) {
    std::lock_guard lock(indexMutex);
    return listIndexLocked(path,records);
}
bool readIndex(const fs::path& path,Bytes& bytes) {
    std::lock_guard lock(indexMutex);
    return mapped(path,indexLimit,[&](View v){
        if (!decode(v,nullptr)) return false;
        bytes.assign(v.begin(),v.end());
        return true;
    });
}
bool writeIndex(const fs::path& path,View bytes) {
    std::lock_guard lock(indexMutex);
    return bytes.size()<=indexLimit && decode(bytes,nullptr) && atomicWrite(path,bytes);
}
bool storePreset(const fs::path& directory,const Lut& lut,View jpeg,Record& record) {
    std::lock_guard lock(indexMutex);
    std::error_code ec;
    auto root=fs::absolute(directory,ec).lexically_normal();
    if (ec) return false;
    fs::create_directories(root/"thumbs",ec);
    if (ec) return false;
    auto path=root/"index.bin";
    std::vector<Record> records;
    if (fs::exists(path,ec) && !listIndexLocked(path,records)) return false;
    if (ec) return false;
    record.id=uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
    for (auto& r:records) {
        if (r.id==UINT64_MAX || r.order==INT32_MAX) return false;
        record.id=std::max(record.id,r.id+1);
        record.order=std::max(record.order,r.order+1);
    }
    auto stem=std::to_string(record.id);
    auto plut=root/(stem+".plut"), thumb=root/"thumbs"/(stem+".jpg");
    record.plut=utf8(plut); record.thumb=utf8(thumb);
    if (!atomicWrite(plut,{reinterpret_cast<const uint8_t*>(&lut),sizeof(lut)})) return false;
    if (!atomicWrite(thumb,jpeg)) { eraseFile(plut); return false; }
    records.push_back(record);
    if (save(path,records)) return true;
    eraseFile(plut); eraseFile(thumb);
    return false;
}
bool renameCollection(const fs::path& path,std::string_view collection,std::string_view name) {
    if (name.empty() || name.size()>65535 || !validText(name)) return false;
    std::lock_guard lock(indexMutex);
    std::vector<Record> records;
    if (!listIndexLocked(path,records)) return false;
    bool found=false;
    for (auto& record:records) {
        if (record.collection!=collection) continue;
        record.collection.assign(name);
        found=true;
    }
    return found && save(path,records);
}
bool editPreset(const fs::path& path,uint64_t id,Edit action,std::string_view name,bool enabled) {
    std::lock_guard lock(indexMutex);
    std::vector<Record> records;
    if (!listIndexLocked(path,records)) return false;
    auto it=std::find_if(records.begin(),records.end(),[&](auto& r){return r.id==id;});
    if (it==records.end() && action!=Edit::remove) return false;
    if (action==Edit::remove) {
        // Paths in a caller-supplied raw index must never authorize arbitrary unlink.
        auto root=path.parent_path(), stem=fs::path(std::to_string(id));
        auto plut=root/stem; plut+=".plut";
        auto thumb=root/"thumbs"/stem; thumb+=".jpg";
        if (it!=records.end()) {
            std::error_code ec;
            auto parent=fs::absolute(path,ec).parent_path().lexically_normal();
            if (ec || fs::u8path(it->plut)!=parent/plut.filename() ||
                fs::u8path(it->thumb)!=parent/"thumbs"/thumb.filename()) return false;
            records.erase(it);
            if (!save(path,records)) return false;
        }
        bool first=eraseFile(plut);
        return eraseFile(thumb) && first;
    }
    if (action==Edit::rename) {
        if (name.empty()) return false;
        it->name=name;
    } else {
        unsigned bit=action==Edit::favorite ? pidx::favorite : pidx::hidden;
        if (enabled) it->flags|=bit; else it->flags&=~bit;
    }
    return save(path,records);
}
}

#include "gl/renderer_policy.h"
#include "cache/storage.h"
#include <cstdio>
#include <chrono>

using namespace presetcam;
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#expr); return 1; } } while(false)

int main() {
    SlotOrder slots;
    for (int i=0;i<16;++i) {
        auto path=std::to_string(i);
        CHECK(slots.find(path)==-1 && slots.oldest()==i);
        CHECK(slots.commit(i,path));
    }
    CHECK(slots.find("0")==0 && slots.oldest()==1);
    CHECK(slots.oldest(1)==2);
    CHECK(slots.commit(1,"new") && slots.find("1")==-1 && slots.find("new")==1);
    CHECK(slots.commit(2,"") && slots.find("")==2 && slots.identity(2));
    for (int i=0;i<64;++i) {
        int slot=slots.oldest(0);
        CHECK(slot>0 && slot<16 && slots.commit(slot,std::to_string(100+i)));
    }
    CHECK(slots.find("0")==0);

    auto near=[](float a,float b){return std::abs(a-b)<1e-5f;};
    auto wide=centerCrop(4.f/3,targetAspect(1,false),false);
    CHECK(near(wide.u(0),0) && near(wide.v(0),.125f) && near(wide.v(1),.875f));
    auto square=centerCrop(4.f/3,targetAspect(2,false),true);
    CHECK(near(square.u(0),.875f) && near(square.u(1),.125f) && near(square.v(.5f),.5f));
    auto normal=centerCrop(4.f/3,targetAspect(0,false),false);
    CHECK(near(normal.u(1),1) && near(normal.v(0),0));
    CHECK(near(targetAspect(1,true),9.f/16));

    Lut lut;
    Bytes bytes(sizeof(lut));
    PlutHeader header{};
    // Exercise the same mapping lifetime and upper bound as the texture upload path.
    std::error_code ec;
    auto root=fs::temp_directory_path(ec);
    CHECK(!ec);
    const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
    auto directory=root/("presetcam-renderer-"+std::to_string(stamp));
    CHECK(fs::create_directory(directory,ec) && !ec);
    struct Cleanup {
        fs::path directory;
        ~Cleanup() { std::error_code ignored; fs::remove_all(directory,ignored); }
    } cleanup{directory};
    const auto path=directory/"candidate.plut";
    auto acceptsFile=[&]{
        return mapped(path,PLUT_TOTAL_BYTES,[&](View file){return validPlut(file,header);});
    };
    auto copy=[&]{ std::memcpy(bytes.data(),&lut,sizeof(lut)); };
    copy();
    CHECK(atomicWrite(path,bytes) && acceptsFile());
    CHECK(atomicWrite(path,View(bytes).first(bytes.size()-1)) && !acceptsFile());
    bytes.push_back(0);
    CHECK(atomicWrite(path,bytes) && !acceptsFile());
    bytes.pop_back();
    for (size_t index : {offsetof(PlutHeader,magic),offsetof(PlutHeader,version),offsetof(PlutHeader,lutSize)}) {
        copy();
        bytes[index]^=1;
        CHECK(atomicWrite(path,bytes) && !acceptsFile());
    }
    lut.header.grainSize=std::numeric_limits<float>::quiet_NaN();
    copy();
    CHECK(!validPlut(bytes,header));

    auto key=shaderKey("v","f","vendor","renderer","3",7);
    CHECK(key==shaderKey("v","f","vendor","renderer","3",7));
    CHECK(key!=shaderKey("x","f","vendor","renderer","3",7));
    CHECK(key!=shaderKey("v","x","vendor","renderer","3",7));
    CHECK(key!=shaderKey("v","f","Vendor","renderer","3",7));
    CHECK(key!=shaderKey("v","f","vendor","Renderer","3",7));
    CHECK(key!=shaderKey("v","f","vendor","renderer","4",7));
    CHECK(key!=shaderKey("v","f","vendor","renderer","3",8));
    return 0;
}

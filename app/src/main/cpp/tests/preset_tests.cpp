#include "parser/batch_importer.h"
#include "cache/sample_thumb_128.h"
#include <miniz.h>
#include <turbojpeg.h>
#include <atomic>
#include <clocale>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

using namespace presetcam;
namespace {
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#expr); return false; } } while (false)
constexpr std::string_view fixture=R"xml(<?xml version="1.0"?>
<rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"
 xmlns:crs="http://ns.adobe.com/camera-raw-settings/1.0/">
 <rdf:Description crs:Exposure2012="+0.35" crs:Temperature="5500" crs:IncrementalTint="-6"
 crs:ColorGradeMidtoneSat="37" crs:RedHue="9" crs:GrainSize="49">
 <crs:Highlights2012>-20</crs:Highlights2012>
 <crs:PostCropVignetteAmount>-32</crs:PostCropVignetteAmount>
 <crs:HueAdjustmentMagenta>18</crs:HueAdjustmentMagenta>
 <crs:Name><rdf:Alt><rdf:li xml:lang="x-default">Ánh sáng</rdf:li></rdf:Alt></crs:Name>
 <crs:ToneCurvePV2012><rdf:Seq><rdf:li>0, 2</rdf:li><rdf:li>255, 243</rdf:li></rdf:Seq></crs:ToneCurvePV2012>
 </rdf:Description></rdf:RDF>)xml";
bool parsers() {
    LightroomParams p;
    CHECK(parseXmp(std::string("\xef\xbb\xbf")+std::string(fixture),p));
    CHECK(p.name=="Ánh sáng" && p.exposure==.35f && p.temperature==0 && p.incrementalTint==-6);
    CHECK(p.curves[0].size()==2 && p.curves[0][1][1]==243 && p.grade[1].sat==37);
    CHECK(p.hue[7]==18 && p.vignette==-32 && p.grainSize==49 && p.primaryHue[0]==9 && p.highlights==-20);
    CHECK(!parseXmp("<broken>",p));
    std::string all(fixture);
    std::string attributes;
    for (std::string channel:{"Red","Orange","Yellow","Green","Aqua","Blue","Purple","Magenta"}) {
        for (std::string prefix:{"HueAdjustment","SaturationAdjustment","LuminanceAdjustment"})
            attributes+=" crs:"+prefix+channel+"=\"12\"";
    }
    all.insert(all.find(" crs:Exposure2012"),attributes);
    all.replace(all.find(">18<"),4,">12<");
    CHECK(parseXmp(all,p));
    for (int i=0;i<8;++i) CHECK(p.hue[i]==12 && p.sat[i]==12 && p.lum[i]==12);
    CHECK(parseLua(R"(s = { title = 'Legacy', value = { settings = {
      Exposure2012 = +0.35, ToneCurvePV2012Blue = {0, 0, 64, 58, 255, 255},
      SplitToningShadowSaturation = 51, ColorGradeShadowSat=0, ConvertToGrayscale=true,
      GrayMixerOrange=42, -- old mixer
      ParametricHighlightSplit=72, BlueSaturation=-9 } } })",p));
    CHECK(p.name=="Legacy" && p.curves[3].size()==3 && p.curves[3][1][1]==58);
    CHECK(p.grayscale && p.grayMixer[1]==42 && p.primarySat[2]==-9 && p.splits[2]==72);
    CHECK(p.splitGrade[0].sat==51 && p.grade[0].sat==0 && p.gradePresent[0]==2);
    CHECK(!parseLua("s={value={ToneCurvePV2012={0,1,2}}}",p));
    std::string deep="s={value=";
    deep+=std::string(40,'{')+std::string(41,'}');
    CHECK(!parseLua(deep,p));
    float v=0;
    CHECK(!number("nan",v) && !number("inf",v) && !number("1x",v) && !number("1e99",v));
    const std::string previous=std::setlocale(LC_NUMERIC,nullptr);
    for (auto candidate:{"de_DE.UTF-8","French_France.1252","fr_FR.UTF-8"}) {
        if (std::setlocale(LC_NUMERIC,candidate)) break;
    }
    bool decimalOk=number(" +1.25e-1 ",v) && v==.125f && !number("1,25",v);
    std::setlocale(LC_NUMERIC,previous.c_str());
    CHECK(decimalOk);
    return true;
}
bool cube() {
    for (int size:{17,64}) {
        std::string text="# test\n\nTITLE \"swizzle\"\nDOMAIN_MIN 0.25 0 0\nDOMAIN_MAX 0.75 1 1\nLUT_3D_SIZE "+std::to_string(size)+"\n";
        for (int b=0;b<size;++b) for (int g=0;g<size;++g) for (int r=0;r<size;++r) {
            char row[96];
            std::snprintf(row,sizeof(row),"%.7f %.7f %.7f\n",b/double(size-1),r/double(size-1),g/double(size-1));
            text+=row;
        }
        Lut lut; std::string name;
        CHECK(parseCube(text,name,lut) && name=="swizzle");
        for (int b=0;b<33;++b) for (int g=0;g<33;++g) for (int r=0;r<33;++r) {
            int i=((b*33+g)*33+r)*4;
            CHECK(std::abs(lut.pixels[i]-quantize(b/32.f))<=1);
            CHECK(std::abs(lut.pixels[i+1]-quantize((r/32.f-.25f)*2))<=1);
            CHECK(std::abs(lut.pixels[i+2]-quantize(g/32.f))<=1 && lut.pixels[i+3]==255);
        }
        CHECK(!parseCube(text+"1 2 3",name,lut));
        CHECK(!parseCube("LUT_3D_SIZE 33\n1 1 1",name,lut));
    }
    return true;
}
bool identityPixels(View pixels) {
    CHECK(pixels.size()==143748);
    for (int b=0;b<33;++b) for (int g=0;g<33;++g) for (int r=0;r<33;++r) {
        int i=((b*33+g)*33+r)*4;
        CHECK(std::abs(pixels[i]-quantize(r/32.f))<=1);
        CHECK(std::abs(pixels[i+1]-quantize(g/32.f))<=1);
        CHECK(std::abs(pixels[i+2]-quantize(b/32.f))<=1 && pixels[i+3]==255);
    }
    return true;
}
bool color() {
    Lut lut;
    bake({},lut);
    CHECK(identityPixels(lut.pixels));
    ThumbnailRGB rgb;
    applyThumbnailLut(lut,rgb);
    for (size_t i=0;i<rgb.size();++i) CHECK(std::abs(rgb[i]-sampleThumb[i])<=1);
    auto curve=spline({{255,0},{0,0},{50,128},{51,129},{90,129},{200,250}});
    for (int i=0;i<256;++i) {
        CHECK(curve[i]>=0 && curve[i]<=1);
        if (i && i<=200) CHECK(curve[i]+1e-6f>=curve[i-1]);
        if (i>200) CHECK(curve[i]<=curve[i-1]+1e-6f);
        if (i>=51 && i<=90) CHECK(std::abs(curve[i]*255-129)<.001f);
    }
    LightroomParams p;
    p.vignette=-50; p.grain=70;
    Lut spatial;
    bake(p,spatial);
    CHECK(spatial.pixels==lut.pixels && spatial.header.flags==3);
    p.exposure=1;
    bake(p,spatial);
    CHECK(spatial.pixels[offset(12,12,12)]>lut.pixels[offset(12,12,12)]);
    return true;
}
bool storage(const fs::path& root) {
    Record identity;
    CHECK(importBytes("identity.lrtemplate","Test","s={value={settings={}}}",root/"identity",identity));
    CHECK(mapped(fs::u8path(identity.plut),143812,[](View v){
        return v.size()==143812 && identityPixels(v.subspan(64));
    }));
    Record r;
    CHECK(importBytes("warm.xmp","Travel",fixture,root,r));
    auto index=root/"index.bin";
    CHECK(mapped(fs::u8path(r.plut),200000,[](View v) {
        CHECK(v.size()==143812 && std::memcmp(v.data(),"PLUT",4)==0);
        PlutHeader h; std::memcpy(&h,v.data(),64);
        CHECK(h.version==1 && h.lutSize==33 && h.flags==(PLUT_FLAG_VIGNETTE|PLUT_FLAG_TONE_APPROX));
        CHECK(std::abs(h.vignetteAmount+.32f)<1e-6f && h.vignetteMidpoint==.5f);
        CHECK(std::abs(h.highlightsApprox+.04f)<1e-6f && std::abs(h.grainSize-.49f)<1e-6f);
        for (auto b:h.reserved) CHECK(b==0);
        return true;
    }));
    CHECK(mapped(fs::u8path(r.thumb),1<<20,[](View v){
        tjhandle handle=tj3Init(TJINIT_DECOMPRESS);
        if (!handle) return false;
        bool ok=tj3DecompressHeader(handle,v.data(),v.size())==0 &&
            tj3Get(handle,TJPARAM_JPEGWIDTH)==128 && tj3Get(handle,TJPARAM_JPEGHEIGHT)==128;
        tj3Destroy(handle);
        return ok;
    }));
    Bytes original;
    CHECK(readIndex(index,original) && std::memcmp(original.data(),"PIDX\1\0\1\0\0\0",10)==0);
    CHECK(!writeIndex(index,View(original).first(original.size()-1)));
    Bytes reread;
    CHECK(readIndex(index,reread) && original==reread);
    CHECK(writeIndex(index,original));
    CHECK(editPreset(index,r.id,Edit::rename,"Tên mới"));
    CHECK(editPreset(index,r.id,Edit::favorite,{},true));
    CHECK(editPreset(index,r.id,Edit::hidden,{},true));
    std::vector<Record> rows;
    CHECK(listIndex(index,rows) && rows.size()==1 && rows[0].flags==3 && rows[0].name=="Tên mới");
    CHECK(editPreset(index,r.id,Edit::hidden,{},false));
    CHECK(listIndex(index,rows) && rows[0].flags==1 && rows[0].collection=="Travel");
    CHECK(renameCollection(index,"Travel","Night"));
    CHECK(listIndex(index,rows) && rows[0].collection=="Night" && rows[0].id==r.id && rows[0].flags==1);
    CHECK(!renameCollection(index,"Travel","Missing"));
    std::atomic<bool> valid=true;
    std::thread reader([&] {
        for (int i=0;i<50;++i) {
            std::vector<Record> snapshot;
            if (!listIndex(index,snapshot) || snapshot.size()!=1) valid=false;
        }
    });
    for (int i=0;i<10;++i) if (!editPreset(index,r.id,Edit::favorite,{},i%2)) valid=false;
    reader.join();
    CHECK(valid && editPreset(index,r.id,Edit::remove));
    std::error_code ec;
    CHECK(!fs::exists(fs::u8path(r.plut),ec) && !fs::exists(fs::u8path(r.thumb),ec));
    CHECK(listIndex(index,rows) && rows.empty() && !fs::exists(root/"index.bin.tmp",ec));
    return true;
}
bool batch(const fs::path& root) {
    auto src=root/"in",group=src/"Nested", out=root/"out";
    std::error_code ec;
    fs::create_directories(group,ec); CHECK(!ec);
    View data{reinterpret_cast<const uint8_t*>(fixture.data()),fixture.size()};
    CHECK(atomicWrite(group/"warm.xmp",data) && atomicWrite(src/".hidden.xmp",data));
    auto zip=src/"Pack.zip";
    mz_zip_archive archive{};
    CHECK(mz_zip_writer_init_heap(&archive,0,0));
    bool ok=true;
    for (auto name:{"nested/a.xmp","b.XMP","__MACOSX/c.xmp",".cache/d.xmp","x.txt"})
        ok=ok && mz_zip_writer_add_mem(&archive,name,data.data(),data.size(),MZ_BEST_SPEED);
    void* memory=nullptr; size_t size=0;
    ok=ok && mz_zip_writer_finalize_heap_archive(&archive,&memory,&size);
    mz_zip_writer_end(&archive);
    if (ok) ok=atomicWrite(zip,{static_cast<const uint8_t*>(memory),size});
    mz_free(memory);
    CHECK(ok);
    int done=0; bool ordered=true;
    auto caller=std::this_thread::get_id();
    int imported=importPaths({src},out,[&](int n,int total){
        ++done;
        ordered&=std::this_thread::get_id()==caller && n==done && total==3;
    });
    CHECK(imported==3 && ordered && done==3);
    std::vector<Record> rows;
    CHECK(listIndex(out/"index.bin",rows) && rows.size()==3);
    CHECK(std::count_if(rows.begin(),rows.end(),[](auto& r){return r.collection=="Pack";})==2);
    CHECK(std::count_if(rows.begin(),rows.end(),[](auto& r){return r.collection=="Nested";})==1);
#ifdef _WIN32
    FILE* file=_wfopen(zip.c_str(),L"rb");
#else
    FILE* file=std::fopen(zip.c_str(),"rb");
#endif
    CHECK(file);
#ifdef _WIN32
    int fd=_fileno(file);
#else
    int fd=fileno(file);
#endif
    int fromFd=importZipFd(fd,"SAF",root/"fd-cache");
    bool callerOwnsFile=std::fseek(file,0,SEEK_SET)==0 && std::fgetc(file)=='P';
    bool rewound=std::fseek(file,0,SEEK_SET)==0;
    auto input=group/"warm.xmp";
#ifdef _WIN32
    FILE* single=_wfopen(input.c_str(),L"rb");
    int singleFd=single ? _fileno(single) : -1;
#else
    FILE* single=std::fopen(input.c_str(),"rb");
    int singleFd=single ? fileno(single) : -1;
#endif
    std::vector<Document> docs{{singleFd,"warm.xmp","Tree"},{fd,"Pack.zip","Archive"}};
    int callbacks=0;
    bool progressOk=true;
    int importedDocs=rewound && single ? importDocuments(docs,root/"documents",[&](int n,int total){
        progressOk &= n==++callbacks && total==3 && std::this_thread::get_id()==caller;
    }) : -1;
    bool stillOpen=single && std::fseek(single,0,SEEK_SET)==0 && std::fseek(file,0,SEEK_SET)==0;
    if (single) std::fclose(single);
    std::fclose(file);
    CHECK(fromFd==2 && callerOwnsFile && stillOpen && importedDocs==3 && progressOk && callbacks==3);
    CHECK(listIndex(root/"documents"/"index.bin",rows) && rows.size()==3);
    CHECK(std::count_if(rows.begin(),rows.end(),[](auto& r){return r.collection=="Archive";})==2);
    CHECK(std::count_if(rows.begin(),rows.end(),[](auto& r){return r.collection=="Tree";})==1);
#ifndef _WIN32
    int ends[2];
    CHECK(pipe(ends)==0);
    constexpr std::string_view lua="s={value={settings={Exposure2012=0.5}}}";
    bool written=write(ends[1],lua.data(),lua.size())==static_cast<ssize_t>(lua.size());
    close(ends[1]);
    Document streamed{ends[0],"stream.lrtemplate","Cloud"};
    int result=importDocuments({&streamed,1},root/"pipe");
    bool closedByCaller=close(ends[0])==0;
    CHECK(written && result==1 && closedByCaller);
#endif
    return true;
}
}
int main(int argc,char** argv) {
    if (argc>=4 && std::string_view(argv[1])=="import") {
        std::vector<fs::path> inputs;
        for (int i=3;i<argc;++i) inputs.push_back(fs::u8path(argv[i]));
        auto start=std::chrono::steady_clock::now();
        int total=0;
        int saved=importPaths(inputs,fs::u8path(argv[2]),[&](int,int count){total=count;});
        auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start);
        std::printf("%d/%d presets, %.2f ms (including storage)\n",saved,total,ms.count());
        return saved>0 && saved==total ? 0 : 1;
    }
    if (argc!=2) return 2;
    std::string_view suite=argv[1];
    if (suite=="parsers") return !parsers();
    if (suite=="cube") return !cube();
    if (suite=="color") return !color();
    if (suite=="profile") {
        // Warm shared transfer/thumbnail tables before timing the single-thread CPU path.
        Lut lut;
        Bytes jpeg;
        constexpr int iterations=50;
        auto start=std::chrono::steady_clock::now();
        for (int i=0;i<=iterations;++i) {
            if (i==1) start=std::chrono::steady_clock::now();
            LightroomParams p;
            if (!parseXmp(fixture,p)) return 1;
            bake(p,lut);
            if (!thumbnail(lut,jpeg)) return 1;
        }
        auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start);
        std::printf("%.3f ms/preset (parse + bake + JPEG, warm), %zu JPEG bytes\n",
                    ms.count()/iterations,jpeg.size());
        ThumbnailRGB rgb;
        start=std::chrono::steady_clock::now();
        for (int i=0;i<iterations;++i) applyThumbnailLut(lut,rgb);
        ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start);
        std::printf("%.3f ms/thumbnail LUT application, sample=%u\n",
                    ms.count()/iterations,unsigned(rgb[0]));
        return 0;
    }
    std::error_code ec;
    auto root=fs::temp_directory_path(ec)/("presetcam-"+std::string(suite)+"-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (ec || !fs::create_directory(root,ec)) return 2;
    bool ok=suite=="storage" ? storage(root) : suite=="batch" && batch(root);
    fs::remove_all(root,ec);
    return ok && !ec ? 0 : 1;
}

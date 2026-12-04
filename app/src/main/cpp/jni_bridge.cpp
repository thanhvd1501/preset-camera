#include <jni.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>
#include <android/hardware_buffer_jni.h>
#include <unordered_map>
#include "capture/hardware_capture.h"
#include <android/native_window_jni.h>
#include <android/surface_texture_jni.h>
#include "egl/render_thread.h"
#include <GLES3/gl3.h>
#include <cstdio>
#include <jconfig.h>
#include <miniz.h>
#include <pugixml.hpp>
#include <turbojpeg.h>

#include "common/neon_math.h"
#include "common/plut_format.h"

#define PRESETCAM_STRING_IMPL(x) #x
#define PRESETCAM_STRING(x) PRESETCAM_STRING_IMPL(x)

#include "parser/batch_importer.h"

namespace {
using namespace presetcam;

// The app owns one preview engine. A generation prevents delayed callbacks targeting a new session.
// Pinning never takes the lifecycle mutex. Destroy unpublishes before draining existing callers.
struct Preview {
    explicit Preview(std::string dir):worker(std::move(dir)) {}
    RenderThread worker;
    std::mutex inputMutex;
    jobject inputRef=nullptr;
};
std::mutex lifecycle;
std::unique_ptr<Preview> preview;
std::atomic<jlong> published{0};
std::atomic<unsigned> callers{0};
jlong generation=0;
class PreviewCall {
public:
    explicit PreviewCall(jlong handle) {
        if (!handle || published.load()!=handle) return;
        callers.fetch_add(1);
        if (published.load()==handle) ptr=preview.get();
        else callers.fetch_sub(1);
    }
    ~PreviewCall() { if (ptr) callers.fetch_sub(1); }
    Preview* ptr=nullptr;
};
bool stringArg(JNIEnv*,jstring,std::string&);
jbyteArray toArray(JNIEnv*,View);
std::mutex captureRegistry;
std::unordered_map<jlong,std::shared_ptr<CaptureThread>> captureEngines;
jlong nextCapture=0;
jbyteArray processCapture(JNIEnv* env,jlong handle,CaptureFrame& frame,jstring path,jintArray crop) {
    jint rect[]={0,0,frame.width,frame.height};
    if (crop) {
        if (env->GetArrayLength(crop)!=4) return nullptr;
        env->GetIntArrayRegion(crop,0,4,rect);
        if (env->ExceptionCheck()) return nullptr;
    }
    if (rect[0]<0 || rect[1]<0 || rect[2]>frame.width || rect[3]>frame.height ||
        rect[0]>=rect[2] || rect[1]>=rect[3]) return nullptr;
    frame.cropX=rect[0];
    frame.cropY=rect[1];
    frame.cropW=rect[2]-rect[0];
    frame.cropH=rect[3]-rect[1];
    if (frame.width<1 || frame.height<1 || frame.width>65500 || frame.height>65500 ||
        frame.quality<1 || frame.quality>100 || frame.rotation<0 || frame.rotation>270 ||
        frame.rotation%90 || (path && !stringArg(env,path,frame.path))) return nullptr;
    frame.intensity=std::isfinite(frame.intensity) ? std::clamp(frame.intensity,0.f,1.f) : 0.f;
    frame.ev=std::isfinite(frame.ev) ? std::clamp(frame.ev,-8.f,8.f) : 0.f;
    frame.temp=std::isfinite(frame.temp) ? std::clamp(frame.temp,-1.f,1.f) : 0.f;
    std::shared_ptr<CaptureThread> engine;
    {
        std::lock_guard lock(captureRegistry);
        auto found=captureEngines.find(handle);
        if (found==captureEngines.end()) return nullptr;
        engine=found->second;
    }
    Jpeg jpeg;
    if (!engine->process(frame,jpeg) || !jpeg.length || jpeg.length>INT32_MAX) return nullptr;
    return toArray(env,{jpeg.data,jpeg.length});
}
bool bytesArg(JNIEnv* env,jbyteArray array,size_t limit,Bytes& out) {
    if (!array) return false;
    auto n=env->GetArrayLength(array);
    if (!n || size_t(n)>limit) return false;
    out.resize(n);
    env->GetByteArrayRegion(array,0,n,reinterpret_cast<jbyte*>(out.data()));
    return !env->ExceptionCheck();
}
jbyteArray toArray(JNIEnv* env,View bytes) {
    auto a=env->NewByteArray(static_cast<jsize>(bytes.size()));
    if (a) env->SetByteArrayRegion(a,0,static_cast<jsize>(bytes.size()),reinterpret_cast<const jbyte*>(bytes.data()));
    return a;
}
// Java's standard UTF-8 codec preserves supplementary characters in paths and PIDX.
bool stringArg(JNIEnv* env,jstring input,std::string& out) {
    if (!input) return false;
    auto cls=env->GetObjectClass(input);
    if (!cls) return false;
    auto method=env->GetMethodID(cls,"getBytes","(Ljava/lang/String;)[B");
    env->DeleteLocalRef(cls);
    if (!method) return false;
    auto charset=env->NewStringUTF("UTF-8");
    if (!charset) return false;
    auto bytes=static_cast<jbyteArray>(env->CallObjectMethod(input,method,charset));
    env->DeleteLocalRef(charset);
    if (env->ExceptionCheck() || !bytes) return false;
    auto n=env->GetArrayLength(bytes);
    out.resize(n);
    if (n) env->GetByteArrayRegion(bytes,0,n,reinterpret_cast<jbyte*>(out.data()));
    env->DeleteLocalRef(bytes);
    return !env->ExceptionCheck() && out.find('\0')==out.npos;
}
bool stringAt(JNIEnv* env,jobjectArray array,jsize i,std::string& value) {
    auto item=static_cast<jstring>(env->GetObjectArrayElement(array,i));
    bool ok=item && stringArg(env,item,value);
    env->DeleteLocalRef(item);
    return ok;
}
jstring javaString(JNIEnv* env,const std::string& text) {
    auto cls=env->FindClass("java/lang/String");
    if (!cls) return nullptr;
    auto ctor=env->GetMethodID(cls,"<init>","([BLjava/lang/String;)V");
    jstring result=nullptr;
    auto encoding=ctor ? env->NewStringUTF("UTF-8") : nullptr;
    auto bytes=encoding ? toArray(env,{reinterpret_cast<const uint8_t*>(text.data()),text.size()}) : nullptr;
    if (bytes && !env->ExceptionCheck())
        result=static_cast<jstring>(env->NewObject(cls,ctor,bytes,encoding));
    env->DeleteLocalRef(bytes); env->DeleteLocalRef(encoding); env->DeleteLocalRef(cls);
    return result;
}
std::string quote(std::string_view s) {
    std::string out="\"";
    for (unsigned char c:s) {
        if (c=='"' || c=='\\') out+='\\';
        if (c<32) {
            char buf[7];
            std::snprintf(buf,sizeof(buf),"\\u%04x",unsigned(c));
            out+=buf;
        } else out+=char(c);
    }
    return out+'"';
}
struct Callback {
    JNIEnv* env;
    jobject ref{};
    jmethodID method{};
    Callback(JNIEnv* e,jobject cb):env(e) {
        if (!cb || !(ref=env->NewGlobalRef(cb))) return;
        auto cls=env->GetObjectClass(ref);
        if (cls) {
            method=env->GetMethodID(cls,"onProgress","(II)V");
            env->DeleteLocalRef(cls);
        }
    }
    void report(int done,int total) {
        // The importer dispatches here on the original JNI caller after releasing its lock.
        if (!env->ExceptionCheck()) env->CallVoidMethod(ref,method,done,total);
    }
    ~Callback() { if (ref) env->DeleteGlobalRef(ref); }
};
}
using namespace presetcam;
extern "C" {
JNIEXPORT jstring JNICALL Java_com_presetcam_bridge_NativeBridge_nativeGetEngineInfo(
        JNIEnv* env, jobject) {
    static_assert(__cplusplus >= 202002L && GL_ES_VERSION_3_0 == 1);
    pugi::xml_document doc;
    const bool xmlOk = doc.load_string("<presetcam/>");
    const bool jpegOk = tj3JPEGBufSize(1, 1, TJSAMP_444) > 0;
    char info[384];
    std::snprintf(info, sizeof(info),
        "C++20 (__cplusplus=%ld)\nARM NEON %s\nGLES 3.0 (headers)\n"
        "pugixml %d.%d.%d: %s\nminiz 3.0.2 (API %s)\n"
        "libjpeg-turbo %s: %s\nsizeof(PlutHeader) = %zu bytes",
        static_cast<long>(__cplusplus), presetcam::hasNeon ? "ON" : "OFF",
        PUGIXML_VERSION / 1000,
        (PUGIXML_VERSION / 10) % 100, PUGIXML_VERSION % 10, xmlOk ? "OK" : "FAIL",
        mz_version(), PRESETCAM_STRING(LIBJPEG_TURBO_VERSION), jpegOk ? "OK" : "FAIL",
        sizeof(PlutHeader));
    return env->NewStringUTF(info);
}

JNIEXPORT jlong JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererCreate(
        JNIEnv* env,jobject,jstring directory) {
    std::string path;
    if (!stringArg(env,directory,path)) return 0;
    std::lock_guard lock(lifecycle);
    if (preview) return 0;
    auto engine=std::make_unique<Preview>(std::move(path));
    if (!engine->worker.start()) return 0;
    preview=std::move(engine);
    published.store(++generation);
    return generation;
}
JNIEXPORT jint JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererAttachSurface(
        JNIEnv* env,jobject,jlong handle,jobject surface,jint width,jint height) {
    PreviewCall call(handle);
    if (!call.ptr || !surface) return -1;
    Window window(ANativeWindow_fromSurface(env,surface),ANativeWindow_release);
    return call.ptr->worker.attach(std::move(window),width,height);
}
JNIEXPORT jboolean JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererSetSurfaceTexture(
        JNIEnv* env,jobject,jlong handle,jobject texture,jint width,jint height,jboolean nativePolling) {
    PreviewCall call(handle);
    if (!call.ptr) return false;
    auto& engine=*call.ptr;
    std::lock_guard lock(engine.inputMutex);
    jobject ref=texture ? env->NewGlobalRef(texture) : nullptr;
    if (texture && !ref) return false;
    Input input(ref ? ASurfaceTexture_fromSurfaceTexture(env,ref) : nullptr,ASurfaceTexture_release);
    if (ref && !input) { env->DeleteGlobalRef(ref); return false; }
    bool ok=engine.worker.setInput(std::move(input),width,height,nativePolling);
    env->DeleteGlobalRef(engine.inputRef);
    engine.inputRef=ok ? ref : nullptr;
    if (!ok) env->DeleteGlobalRef(ref);
    return ok;
}
JNIEXPORT void JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererResizeSurface(
        JNIEnv*,jobject,jlong handle,jint width,jint height) {
    PreviewCall call(handle);
    if (call.ptr) call.ptr->worker.resize(width,height);
}
JNIEXPORT void JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererDetachSurface(
        JNIEnv*,jobject,jlong handle) {
    PreviewCall call(handle);
    if (call.ptr) call.ptr->worker.detach();
}
JNIEXPORT void JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererPause(
        JNIEnv*,jobject,jlong handle) {
    PreviewCall call(handle);
    if (call.ptr) call.ptr->worker.pause(true);
}
JNIEXPORT void JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererResume(
        JNIEnv*,jobject,jlong handle) {
    PreviewCall call(handle);
    if (call.ptr) call.ptr->worker.pause(false);
}
JNIEXPORT void JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererOnFrameAvailable(
        JNIEnv*,jobject,jlong handle,jfloatArray,jlong) {
    PreviewCall call(handle);
    if (call.ptr) call.ptr->worker.notifyFrameAvailable();
}
JNIEXPORT void JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererCameraRotation(
        JNIEnv*,jobject,jlong handle,jint degrees) {
    PreviewCall call(handle);
    if (call.ptr) call.ptr->worker.cameraRotation(degrees);
}
JNIEXPORT void JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererNotifyFrameAvailable(
        JNIEnv*,jobject,jlong handle) {
    PreviewCall call(handle);
    if (call.ptr) call.ptr->worker.notifyFrameAvailable();
}
JNIEXPORT void JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererSetPreset(
        JNIEnv* env,jobject,jlong handle,jstring path) {
    PreviewCall call(handle);
    std::string value;
    if (call.ptr && (!path || stringArg(env,path,value))) call.ptr->worker.preset(std::move(value),false);
}
JNIEXPORT void JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererPrefetchPresets(
        JNIEnv* env,jobject,jlong handle,jobjectArray paths) {
    PreviewCall call(handle);
    if (!call.ptr || !paths) return;
    auto count=env->GetArrayLength(paths);
    for (jsize i=0;i<count;++i) {
        std::string value;
        if (!stringAt(env,paths,i,value)) return;
        call.ptr->worker.preset(std::move(value),true);
    }
}
JNIEXPORT void JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererSetPreviewTiles(
        JNIEnv* env,jobject,jlong handle,jobjectArray paths,jintArray bounds) {
    PreviewCall call(handle);
    if (!call.ptr || !paths || !bounds) return;
    int count=env->GetArrayLength(paths);
    int length=env->GetArrayLength(bounds);
    if (length!=2+4LL*count) return;
    std::vector<jint> rects(length);
    env->GetIntArrayRegion(bounds,0,length,rects.data());
    if (env->ExceptionCheck() || rects[1]<rects[0]) return;
    std::vector<PreviewTile> tiles(count);
    for (int i=0;i<count;++i) {
        auto& tile=tiles[i];
        if (!stringAt(env,paths,i,tile.path)) return;
        auto rect=rects.data()+2+4*i;
        tile.x=rect[0]; tile.top=rect[1]; tile.width=rect[2]; tile.height=rect[3];
        if (tile.width<=0 || tile.height<=0) return;
    }
    call.ptr->worker.previewTiles(std::move(tiles),rects[0],rects[1]);
}
JNIEXPORT void JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererSetParams(
        JNIEnv*,jobject,jlong handle,jfloat intensity,jfloat ev,jfloat temp,jint aspect,
        jboolean mirror,jboolean before) {
    PreviewCall call(handle);
    if (call.ptr) call.ptr->worker.params(intensity,ev,temp,aspect,mirror,before);
}
JNIEXPORT jfloatArray JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererFocusUv(
        JNIEnv* env,jobject,jlong handle,jfloat x,jfloat y) {
    PreviewCall call(handle);
    jfloat uv[2];
    if (!call.ptr || !std::isfinite(x) || !std::isfinite(y) ||
        !call.ptr->worker.focusUv(x,y,uv[0],uv[1])) return nullptr;
    auto result=env->NewFloatArray(2);
    if (result) env->SetFloatArrayRegion(result,0,2,uv);
    return result;
}
JNIEXPORT void JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRendererDestroy(
        JNIEnv* env,jobject,jlong handle) {
    std::lock_guard lock(lifecycle);
    if (!handle || handle!=published.load()) return;
    published.store(0);
    while (callers.load()!=0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    jobject ref=preview->inputRef;
    preview.reset(); // Join the GL thread before releasing Java's strong reference.
    env->DeleteGlobalRef(ref);
}

JNIEXPORT jlong JNICALL Java_com_presetcam_bridge_NativeBridge_nativeCaptureEngineCreate(JNIEnv*,jobject) {
    auto engine=std::make_shared<CaptureThread>();
    std::lock_guard lock(captureRegistry);
    captureEngines.emplace(++nextCapture,std::move(engine));
    return nextCapture;
}
JNIEXPORT void JNICALL Java_com_presetcam_bridge_NativeBridge_nativeCaptureEngineDestroy(JNIEnv*,jobject,jlong handle) {
    decltype(captureEngines)::node_type retired;
    { std::lock_guard lock(captureRegistry); retired=captureEngines.extract(handle); }
}
JNIEXPORT jbyteArray JNICALL Java_com_presetcam_bridge_NativeBridge_nativeProcessCaptureHardwareBuffer(
        JNIEnv* env,jobject,jlong handle,jobject buffer,
        jint width,jint height,jint rotation,jstring path,jfloat intensity,jfloat ev,jfloat temp,jint aspect,jboolean mirror,jint quality,jboolean full,jintArray crop) {
    CaptureFrame f;
    f.width=width;
    f.height=height;
    f.rotation=rotation;
    f.aspect=aspect;
    f.quality=quality;
    f.full=full;
    f.mirror=mirror;
    f.intensity=intensity;
    f.ev=ev;
    f.temp=temp;
    if (!buffer) return nullptr;
    f.input=AHardwareBuffer_fromHardwareBuffer(env,buffer);
    if (!f.input) return nullptr;
    AHardwareBuffer_acquire(f.input);
    std::unique_ptr<AHardwareBuffer,decltype(&AHardwareBuffer_release)> held(f.input,AHardwareBuffer_release);
    AHardwareBuffer_Desc desc{};
    AHardwareBuffer_describe(f.input,&desc);
    if (!(desc.usage&AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE) ||
        desc.width!=uint32_t(width) || desc.height!=uint32_t(height)) return nullptr;
    return processCapture(env,handle,f,path,crop);
}
JNIEXPORT jbyteArray JNICALL Java_com_presetcam_bridge_NativeBridge_nativeProcessCaptureYuvPlanes(
        JNIEnv* env,jobject,jlong handle,jobject y,jobject u,jobject v,
        jint yr,jint ur,jint vr,jint yp,jint up,jint vp,
        jint width,jint height,jint rotation,jstring path,jfloat intensity,jfloat ev,jfloat temp,jint aspect,jboolean mirror,jint quality,jboolean full,jint dataSpace,jintArray crop) {
    CaptureFrame f;
    f.width=width;
    f.height=height;
    f.rotation=rotation;
    f.aspect=aspect;
    f.quality=quality;
    f.full=full;
    f.mirror=mirror;
    f.intensity=intensity;
    f.ev=ev;
    f.temp=temp;
    jobject buffers[]={y,u,v};
    int rows[]={yr,ur,vr},pixels[]={yp,up,vp};
    for (int i=0;i<3;++i) {
        if (!buffers[i]) return nullptr;
        f.planes[i]={static_cast<const uint8_t*>(env->GetDirectBufferAddress(buffers[i])),
                     env->GetDirectBufferCapacity(buffers[i]),rows[i],pixels[i]};
    }
    f.dataSpace=dataSpace;
    return processCapture(env,handle,f,path,crop);
}
JNIEXPORT jbyteArray JNICALL Java_com_presetcam_bridge_NativeBridge_nativeCaptureFromHardwareBuffer(
        JNIEnv* env,jobject self,jlong handle,jobject buffer,
        jint width,jint height,jint rotation,jstring path,jfloat intensity,jfloat ev,jfloat temp,jint aspect,jboolean mirror,jint quality) {
    return Java_com_presetcam_bridge_NativeBridge_nativeProcessCaptureHardwareBuffer(env,self,handle,buffer,
        width,height,rotation,path,intensity,ev,temp,aspect,mirror,quality,false,nullptr);
}
JNIEXPORT jbyteArray JNICALL Java_com_presetcam_bridge_NativeBridge_nativeCaptureFromYuvPlanes(
        JNIEnv* env,jobject self,jlong handle,jobject y,jobject u,jobject v,jint yr,jint uv,jint pixel,
        jint width,jint height,jint rotation,jstring path,jfloat intensity,jfloat ev,jfloat temp,jint aspect,jboolean mirror,jint quality) {
    return Java_com_presetcam_bridge_NativeBridge_nativeProcessCaptureYuvPlanes(env,self,handle,y,u,v,yr,uv,uv,1,pixel,pixel,
        width,height,rotation,path,intensity,ev,temp,aspect,mirror,quality,false,0,nullptr);
}

JNIEXPORT jstring JNICALL Java_com_presetcam_bridge_NativeBridge_nativeBakeFromBytes(
        JNIEnv* env,jobject,jstring file,jstring collection,jbyteArray raw,jstring directory) {
    std::string name,group,dir;
    Bytes data;
    if (!stringArg(env,file,name) || !stringArg(env,collection,group) ||
        !stringArg(env,directory,dir) || !bytesArg(env,raw,presetLimit,data)) return nullptr;
    Record r;
    if (!importBytes(name,group,{reinterpret_cast<const char*>(data.data()),data.size()},
                     fs::u8path(dir),r)) return nullptr;
    std::string json="{\"id\":"+std::to_string(r.id)+",\"name\":"+quote(r.name)+
        ",\"collection\":"+quote(r.collection)+",\"plut\":"+quote(r.plut)+
        ",\"thumb\":"+quote(r.thumb)+",\"order\":"+std::to_string(r.order)+",\"flags\":0}";
    return javaString(env,json);
}

JNIEXPORT jint JNICALL Java_com_presetcam_bridge_NativeBridge_nativeBakeZipArchive(
        JNIEnv* env,jobject,jint fd,jstring collection,jstring directory,jobject callback) {
    std::string group,dir;
    if (!stringArg(env,collection,group) || !stringArg(env,directory,dir)) return -1;
    Callback cb(env,callback);
    if (!cb.method) return -1;
    return importZipFd(fd,group,fs::u8path(dir),[&](int n,int total){cb.report(n,total);});
}

JNIEXPORT jint JNICALL Java_com_presetcam_bridge_NativeBridge_nativeImportPaths(
        JNIEnv* env,jobject,jobjectArray paths,jstring directory,jobject callback) {
    std::string dir;
    if (!paths || !stringArg(env,directory,dir)) return -1;
    std::vector<fs::path> files;
    auto count=env->GetArrayLength(paths);
    for (jsize i=0;i<count;++i) {
        std::string value;
        if (!stringAt(env,paths,i,value)) return -1;
        files.push_back(fs::u8path(value));
    }
    Callback cb(env,callback);
    if (!cb.method) return -1;
    return importPaths(files,fs::u8path(dir),[&](int n,int total){cb.report(n,total);});
}

JNIEXPORT jint JNICALL Java_com_presetcam_bridge_NativeBridge_nativeImportDocuments(
        JNIEnv* env,jobject,jintArray fds,jobjectArray names,jobjectArray collections,
        jstring directory,jobject callback) {
    std::string dir;
    if (!fds || !names || !collections || !stringArg(env,directory,dir) || dir.empty()) return -1;
    jsize count=env->GetArrayLength(fds);
    if (env->GetArrayLength(names)!=count || env->GetArrayLength(collections)!=count) return -1;
    std::vector<jint> descriptors(count);
    if (count) env->GetIntArrayRegion(fds,0,count,descriptors.data());
    if (env->ExceptionCheck()) return -1;
    std::vector<Document> documents(count);
    for (jsize i=0;i<count;++i) {
        documents[i].fd=descriptors[i];
        if (!stringAt(env,names,i,documents[i].name) ||
            !stringAt(env,collections,i,documents[i].collection)) return -1;
    }
    Callback cb(env,callback);
    if (!cb.method) return -1;
    return importDocuments(documents,fs::u8path(dir),[&](int n,int total){cb.report(n,total);});
}

JNIEXPORT jbyteArray JNICALL Java_com_presetcam_bridge_NativeBridge_nativeReadIndex(
        JNIEnv* env,jobject,jstring path) {
    std::string text;
    Bytes bytes;
    if (!stringArg(env,path,text) || !readIndex(fs::u8path(text),bytes)) return nullptr;
    return toArray(env,bytes);
}
JNIEXPORT jboolean JNICALL Java_com_presetcam_bridge_NativeBridge_nativeWriteIndex(
        JNIEnv* env,jobject,jstring path,jbyteArray raw) {
    std::string text;
    Bytes bytes;
    return stringArg(env,path,text) && bytesArg(env,raw,indexLimit,bytes) && writeIndex(fs::u8path(text),bytes);
}
JNIEXPORT jboolean JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRenameCollection(
        JNIEnv* env,jobject,jstring path,jstring group,jstring name) {
    std::string index,collection,value;
    return stringArg(env,path,index) && stringArg(env,group,collection) && stringArg(env,name,value) &&
           renameCollection(fs::u8path(index),collection,value);
}
JNIEXPORT jboolean JNICALL Java_com_presetcam_bridge_NativeBridge_nativeRenamePreset(
        JNIEnv* env,jobject,jstring path,jlong id,jstring name) {
    std::string text,value;
    return stringArg(env,path,text) && stringArg(env,name,value) && editPreset(fs::u8path(text),id,Edit::rename,value);
}
JNIEXPORT jboolean JNICALL Java_com_presetcam_bridge_NativeBridge_nativeSetFavorite(
        JNIEnv* env,jobject,jstring path,jlong id,jboolean value) {
    std::string text;
    return stringArg(env,path,text) && editPreset(fs::u8path(text),id,Edit::favorite,{},value);
}
JNIEXPORT jboolean JNICALL Java_com_presetcam_bridge_NativeBridge_nativeSetHidden(
        JNIEnv* env,jobject,jstring path,jlong id,jboolean value) {
    std::string text;
    return stringArg(env,path,text) && editPreset(fs::u8path(text),id,Edit::hidden,{},value);
}
JNIEXPORT jboolean JNICALL Java_com_presetcam_bridge_NativeBridge_nativeDeletePreset(
        JNIEnv* env,jobject,jstring path,jlong id) {
    std::string text;
    return stringArg(env,path,text) && editPreset(fs::u8path(text),id,Edit::remove);
}
} // extern "C"

#include "hardware_capture.h"
#include "capture_policy.h"
#include "yuv_fallback.h"
#include "egl/egl_core.h"
#include "gl/shaders.h"
#include "gl/shader_cache.h"
#include "gl/renderer_policy.h"
#include "cache/storage.h"
#include <GLES2/gl2ext.h>
#include <android/log.h>
#include <pthread.h>
#include <algorithm>
#include <climits>
#include <cstring>
#include <memory>
#include <vector>

namespace presetcam {
namespace {
template<class T> T proc(const char* name) { return reinterpret_cast<T>(eglGetProcAddress(name)); }
struct Extensions {
    PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC client{};
    PFNEGLCREATEIMAGEKHRPROC create{};
    PFNEGLDESTROYIMAGEKHRPROC destroy{};
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC bind{};
    PFNEGLCREATESYNCKHRPROC fence{};
    PFNEGLCLIENTWAITSYNCKHRPROC wait{};
    PFNEGLDESTROYSYNCKHRPROC dropFence{};
    bool load() {
        client=proc<decltype(client)>("eglGetNativeClientBufferANDROID");
        create=proc<decltype(create)>("eglCreateImageKHR");
        destroy=proc<decltype(destroy)>("eglDestroyImageKHR");
        bind=proc<decltype(bind)>("glEGLImageTargetTexture2DOES");
        fence=proc<decltype(fence)>("eglCreateSyncKHR");
        wait=proc<decltype(wait)>("eglClientWaitSyncKHR");
        dropFence=proc<decltype(dropFence)>("eglDestroySyncKHR");
        return client && create && destroy && bind;
    }
    void complete(EGLDisplay d) const {
        if (fence && wait && dropFence) {
            EGLSyncKHR sync=fence(d,EGL_SYNC_FENCE_KHR,nullptr);
            if (sync!=EGL_NO_SYNC_KHR) {
                auto result=wait(d,sync,EGL_SYNC_FLUSH_COMMANDS_BIT_KHR,EGL_FOREVER_KHR);
                dropFence(d,sync);
                if (result==EGL_CONDITION_SATISFIED_KHR) return;
            }
        }
        glFinish();
    }
};
struct ImageTexture {
    const Extensions& ext;
    EGLDisplay display;
    EGLImageKHR image=EGL_NO_IMAGE_KHR;
    GLuint texture=0;
    bool import(AHardwareBuffer* buffer,GLenum target) {
        if (!ext.client || !ext.create || !ext.destroy || !ext.bind) return false;
        auto client=ext.client(buffer);
        if (!client) return false;
        const EGLint attrs[]={EGL_IMAGE_PRESERVED_KHR,EGL_TRUE,EGL_NONE};
        image=ext.create(display,EGL_NO_CONTEXT,EGL_NATIVE_BUFFER_ANDROID,client,attrs);
        if (image==EGL_NO_IMAGE_KHR) return false;
        glGenTextures(1,&texture);
        glBindTexture(target,texture);
        glTexParameteri(target,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(target,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(target,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(target,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        ext.bind(target,image);
        return glGetError()==GL_NO_ERROR;
    }
    ~ImageTexture() {
        glDeleteTextures(1,&texture);
        if (image!=EGL_NO_IMAGE_KHR) ext.destroy(display,image);
    }
};
struct Target {
    AHardwareBuffer* buffer=nullptr;
    ImageTexture attachment;
    GLuint fbo=0;
    GLuint fallbackTexture=0;
    int width=0,height=0;
    bool locked=false,hardware=false;
    Target(const Extensions& ext,EGLDisplay d):attachment{ext,d} {}
    ~Target() {
        if (locked) AHardwareBuffer_unlock(buffer,nullptr);
        glDeleteFramebuffers(1,&fbo);
        glDeleteTextures(1,&fallbackTexture);
        if (buffer) AHardwareBuffer_release(buffer);
    }
    bool create(Tile tile) {
        AHardwareBuffer_Desc desc{};
        desc.width=tile.w;
        desc.height=tile.h;
        desc.layers=1;
        desc.format=AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
        desc.usage=AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
        width=tile.w;
        height=tile.h;
        glActiveTexture(GL_TEXTURE4);
        hardware=AHardwareBuffer_allocate(&desc,&buffer)==0 && attachment.import(buffer,GL_TEXTURE_2D);
        glGenFramebuffers(1,&fbo);
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        if (hardware) {
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,attachment.texture,0);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE) return true;
            hardware=false;
        }
        // The gralloc combination GPU_COLOR_OUTPUT + CPU_READ is driver-dependent.
        while (glGetError()!=GL_NO_ERROR) {}
        glGenTextures(1,&fallbackTexture);
        glBindTexture(GL_TEXTURE_2D,fallbackTexture);
        glTexStorage2D(GL_TEXTURE_2D,1,GL_RGBA8,width,height);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,fallbackTexture,0);
        return glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    }
    uint8_t* read(int& pitch,std::vector<uint8_t>& readback) {
        void* pixels=nullptr;
        if (!hardware || AHardwareBuffer_lock(buffer,AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN,-1,nullptr,&pixels)!=0) {
            pitch=width*4;
            readback.resize(size_t(pitch)*height);
            glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,readback.data());
            return glGetError()==GL_NO_ERROR ? readback.data() : nullptr;
        }
        locked=true;
        AHardwareBuffer_Desc desc{};
        AHardwareBuffer_describe(buffer,&desc);
        if (desc.stride<desc.width || desc.stride>INT_MAX/4) return nullptr;
        pitch=int(desc.stride)*4;
        return static_cast<uint8_t*>(pixels);
    }
};
class Offscreen {
    EglCore egl;
    Extensions ext;
    GLuint external=0,planes=0,lut=0,planeTextures[3]{};
    int limit=0,maxTexture=0;
    bool initialize() {
        if (!egl.initialize()) return false;
        ext.load();
        const auto source=std::string(shaders::captureHeader)+shaders::colorCore+shaders::captureMain;
        planes=captureProgram(shaders::captureVertex,"#version 300 es\n#define PLANES\n"+source);
        external=captureProgram(shaders::captureVertex,
            "#version 300 es\n#extension GL_OES_EGL_image_external_essl3 : require\n"+source);
        glGetIntegerv(GL_MAX_TEXTURE_SIZE,&maxTexture);
        GLint viewport[2]{};
        glGetIntegerv(GL_MAX_VIEWPORT_DIMS,viewport);
        limit=std::min({maxTexture,viewport[0],viewport[1],4096});
        glGenTextures(3,planeTextures);
        for (GLuint id:planeTextures) {
            glBindTexture(GL_TEXTURE_2D,id);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        }
        glGenTextures(1,&lut);
        glBindTexture(GL_TEXTURE_3D,lut);
        glTexStorage3D(GL_TEXTURE_3D,1,GL_RGBA8,33,33,33);
        for (auto axis:{GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T,GL_TEXTURE_WRAP_R})
            glTexParameteri(GL_TEXTURE_3D,axis,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_3D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glDisable(GL_DITHER);
        return planes && limit>4 && glGetError()==GL_NO_ERROR;
    }
    bool ready=false;
public:
    Offscreen() { ready=initialize(); }
    ~Offscreen() {
        if (egl.current()) {
            glDeleteTextures(1,&lut);
            glDeleteTextures(3,planeTextures);
            glDeleteProgram(planes);
            glDeleteProgram(external);
        }
        egl.shutdown();
    }
    bool render(const CaptureFrame& f,Jpeg& jpeg) {
        if (!ready) return false;
        while (glGetError()!=GL_NO_ERROR) {}
        GLuint program=f.input ? external : planes;
        if (!program || (f.input && std::max(f.width,f.height)>maxTexture)) return false;
        EGLDisplay d=egl.getDisplay();
        ImageTexture input{ext,d};
        glActiveTexture(GL_TEXTURE0);
        if (f.input && !input.import(f.input,GL_TEXTURE_EXTERNAL_OES)) return false;
        __android_log_print(ANDROID_LOG_DEBUG,"PresetCam","Capture input %s, %dx%d",
                            f.input ? "EGL_NATIVE_BUFFER_ANDROID" : "YUV planes",f.width,f.height);
        glUseProgram(program);
        auto loc=[&](const char* name){ return glGetUniformLocation(program,name); };
        if (f.input) glUniform1i(loc("uCameraTex"),0);
        else {
            glUniform1i(loc("uY"),0);
            glUniform1i(loc("uU"),1);
            glUniform1i(loc("uV"),2);
        }
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_3D,lut);
        PlutHeader h{};
        bool graded=!f.path.empty() && mapped(fs::u8path(f.path),PLUT_TOTAL_BYTES,[&](View bytes) {
            if (!validPlut(bytes,h)) return false;
            glTexSubImage3D(GL_TEXTURE_3D,0,0,0,0,33,33,33,GL_RGBA,GL_UNSIGNED_BYTE,bytes.data()+sizeof(h));
            return glGetError()==GL_NO_ERROR;
        });
        if (!graded) h={};
        Size out=outputSize(f.cropW,f.cropH,f.rotation,f.aspect);
        glUniform1i(loc("uLutTex"),3);
        glUniform2i(loc("uSource"),f.cropW,f.cropH);
        glUniform2i(loc("uBufferSize"),f.width,f.height);
        glUniform2i(loc("uCropOrigin"),f.cropX,f.cropY);
        glUniform2i(loc("uOutput"),out.w,out.h);
        glUniform1i(loc("uRotation"),f.rotation);
        glUniform1i(loc("uMirror"),f.mirror);
        glUniform1f(loc("uAspect"),float(out.w)/out.h);
        glUniform1f(loc("uEvDelta"),f.ev);
        glUniform1f(loc("uTempDelta"),f.temp);
        glUniform1f(loc("uIntensity"),graded ? f.intensity : 0.f);
        glUniform2f(loc("uTone"),h.flags&PLUT_FLAG_TONE_APPROX ? h.highlightsApprox : 0,
                    h.flags&PLUT_FLAG_TONE_APPROX ? h.shadowsApprox : 0);
        glUniform2f(loc("uGrain"),h.flags&PLUT_FLAG_GRAIN ? h.grainAmount : 0,h.grainSize);
        glUniform2f(loc("uVignette"),h.flags&PLUT_FLAG_VIGNETTE ? h.vignetteAmount : 0,h.vignetteMidpoint);
        glUniform1ui(loc("uFrameSeed"),0);
        CaptureTilingPolicy policy{out,limit};
        std::unique_ptr<StripEncoder,decltype(&releaseStrips)> encoder(nullptr,releaseStrips);
        std::vector<uint8_t> strip,scratch,readback;
        if (policy.tiled()) {
            encoder.reset(beginStrips(out.w,out.h,f.quality,f.full));
            if (!encoder) return false;
            strip.resize(size_t(out.w)*policy.at(0,0).h*4);
        }
        for (int y=0;y<out.h;) {
            int rows=policy.at(0,y).h;
            for (int x=0;x<out.w;) {
                Tile tile=policy.at(x,y);
                Target target(ext,d);
                if (!target.create(tile)) return false;
                if (!f.input && !uploadPlanes(f,out,tile,program,planeTextures,scratch)) return false;
                glViewport(0,0,tile.w,tile.h);
                glUniform2f(loc("uTileOffset"),tile.offsetX,tile.offsetY);
                glUniform2f(loc("uTileScale"),tile.scaleX,tile.scaleY);
                glDrawArrays(GL_TRIANGLES,0,3);
                ext.complete(d);
                if (glGetError()!=GL_NO_ERROR) return false;
                int pitch=0;
                auto pixels=target.read(pitch,readback);
                if (!pixels) return false;
                if (!encoder) return jpeg.compress(pixels,out.w,pitch,out.h,f.quality,f.full);
                for (int row=0;row<rows;++row)
                    std::memcpy(strip.data()+(size_t(row)*out.w+x)*4,pixels+size_t(row)*pitch,size_t(tile.w)*4);
                x+=tile.w;
            }
            if (!writeStrip(encoder.get(),strip.data(),out.w*4,rows)) return false;
            y+=rows;
        }
        jpeg.scanlines=true;
        return finishStrips(encoder.get(),&jpeg.data,&jpeg.length);
    }
};
}
CaptureThread::CaptureThread():worker_(&CaptureThread::run,this) {}
CaptureThread::~CaptureThread() {
    { std::lock_guard lock(mutex_); stop_=true; }
    signal_.notify_all();
    worker_.join();
}
bool CaptureThread::process(const CaptureFrame& frame,Jpeg& jpeg) {
    std::lock_guard submit(submission_);
    std::unique_lock lock(mutex_);
    frame_=&frame;
    jpeg_=&jpeg;
    signal_.notify_all();
    signal_.wait(lock,[&]{return !frame_;});
    return ok_;
}
void CaptureThread::run() {
    pthread_setname_np(pthread_self(),"CaptureThread");
    Offscreen engine;
    std::unique_lock lock(mutex_);
    for (;;) {
        signal_.wait(lock,[&]{return stop_ || frame_;});
        if (stop_) break;
        lock.unlock();
        bool ok=engine.render(*frame_,*jpeg_);
        lock.lock();
        ok_=ok;
        frame_=nullptr;
        signal_.notify_all();
    }
}
}

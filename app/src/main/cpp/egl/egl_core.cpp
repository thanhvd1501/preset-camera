#include "egl_core.h"
#include <vector>
#include <mutex>
#ifndef EGL_OPENGL_ES3_BIT_KHR
#define EGL_OPENGL_ES3_BIT_KHR 0x0040
#endif

namespace presetcam {
namespace {
// EGL initialization is display-wide. Either independent context may retire first.
std::mutex displayMutex;
unsigned displayUsers=0;
bool retainDisplay(EGLDisplay display) {
    std::lock_guard lock(displayMutex);
    if (!displayUsers && !eglInitialize(display,nullptr,nullptr)) return false;
    ++displayUsers;
    return true;
}
void releaseDisplay(EGLDisplay display) {
    std::lock_guard lock(displayMutex);
    if (--displayUsers==0) eglTerminate(display);
}
}
bool EglCore::initialize() {
    display_=eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display_==EGL_NO_DISPLAY || !retainDisplay(display_)) return false;
    initialized_=true;
    if (!eglBindAPI(EGL_OPENGL_ES_API)) return false;
    const EGLint attrs[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT_KHR,EGL_SURFACE_TYPE,
        EGL_WINDOW_BIT|EGL_PBUFFER_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,
        EGL_ALPHA_SIZE,8,EGL_DEPTH_SIZE,0,EGL_STENCIL_SIZE,0,EGL_NONE};
    EGLint count=0;
    if (!eglChooseConfig(display_,attrs,nullptr,0,&count) || count<=0) return false;
    std::vector<EGLConfig> configs(count);
    if (!eglChooseConfig(display_,attrs,configs.data(),count,&count)) return false;
    for (int i=0;i<count && !config_;++i) {
        bool rgba8=true;
        for (EGLint channel : {EGL_RED_SIZE,EGL_GREEN_SIZE,EGL_BLUE_SIZE,EGL_ALPHA_SIZE}) {
            EGLint bits=0;
            if (!eglGetConfigAttrib(display_,configs[i],channel,&bits) || bits!=8) rgba8=false;
        }
        if (rgba8) config_=configs[i];
    }
    if (!config_) return false;
    const EGLint client[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
    context_=eglCreateContext(display_,config_,EGL_NO_CONTEXT,client);
    if (context_==EGL_NO_CONTEXT) return false;
    const EGLint size[]={EGL_WIDTH,1,EGL_HEIGHT,1,EGL_NONE};
    parking_=eglCreatePbufferSurface(display_,config_,size);
    if (parking_==EGL_NO_SURFACE || !eglMakeCurrent(display_,parking_,parking_,context_)) return false;
    return true;
}
bool EglCore::attach(Window window) {
    if (lost_ || !window || !detach()) return false;
    EGLint visual=0;
    if (!eglGetConfigAttrib(display_,config_,EGL_NATIVE_VISUAL_ID,&visual) ||
        ANativeWindow_setBuffersGeometry(window.get(),0,0,visual)!=0) return false;
    EGLSurface next=eglCreateWindowSurface(display_,config_,window.get(),nullptr);
    if (next==EGL_NO_SURFACE) { lost_=eglGetError()==EGL_CONTEXT_LOST; return false; }
    if (!eglMakeCurrent(display_,next,next,context_)) {
        lost_=eglGetError()==EGL_CONTEXT_LOST;
        eglDestroySurface(display_,next);
        return false;
    }
    surface_=next;
    window_=std::move(window);
    eglSwapInterval(display_,1);
    return true;
}
bool EglCore::detach() {
    if (surface_==EGL_NO_SURFACE) return !lost_;
    if (!eglMakeCurrent(display_,parking_,parking_,context_)) {
        lost_=true;
        eglMakeCurrent(display_,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    }
    eglDestroySurface(display_,surface_);
    surface_=EGL_NO_SURFACE;
    window_.reset();
    return !lost_;
}
bool EglCore::present() {
    if (eglSwapBuffers(display_,surface_)) return true;
    lost_=eglGetError()==EGL_CONTEXT_LOST;
    detach();
    return false;
}
void EglCore::shutdown() {
    if (initialized_) {
        eglMakeCurrent(display_,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        if (drawable()) eglDestroySurface(display_,surface_);
        if (parking_!=EGL_NO_SURFACE) eglDestroySurface(display_,parking_);
        if (context_!=EGL_NO_CONTEXT) eglDestroyContext(display_,context_);
        releaseDisplay(display_);
    }
    window_.reset();
    eglReleaseThread();
}
}

#pragma once
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <android/native_window.h>
#include <memory>

namespace presetcam {
using Window=std::unique_ptr<ANativeWindow,decltype(&ANativeWindow_release)>;
class EglCore {
public:
    bool initialize();
    bool attach(Window window);
    bool detach();
    bool present();
    bool drawable() const { return surface_!=EGL_NO_SURFACE; }
    bool current() const { return context_!=EGL_NO_CONTEXT && eglGetCurrentContext()==context_; }
    bool lost() const { return lost_; }
    EGLDisplay getDisplay() const { return display_; }
    EGLContext getContext() const { return context_; }
    EGLConfig getConfig() const { return config_; }
    void shutdown();
private:
    EGLDisplay display_=EGL_NO_DISPLAY;
    EGLContext context_=EGL_NO_CONTEXT;
    EGLConfig config_{};
    EGLSurface parking_=EGL_NO_SURFACE,surface_=EGL_NO_SURFACE;
    Window window_{nullptr,ANativeWindow_release};
    bool lost_=false,initialized_=false;
};
}

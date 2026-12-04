#pragma once
#include "egl_core.h"
#include "gl/lut_cache.h"
#include <android/surface_texture.h>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace presetcam {
using Input=std::unique_ptr<ASurfaceTexture,decltype(&ASurfaceTexture_release)>;
struct PreviewTile {
    std::string path;
    int x{},top{},width{},height{};
    GLuint texture{};
    PlutHeader header{};
};

// Owner stops callers before destruction. Synchronous surface operations run on a lifecycle worker.
class RenderThread {
public:
    explicit RenderThread(std::string dir):cacheDir_(std::move(dir)) {}
    ~RenderThread();
    bool start();
    int attach(Window window,int w,int h);
    bool setInput(Input input,int width,int height,bool nativePolling=false);
    void resize(int w,int h);
    void detach();
    void pause(bool value);
    void notifyFrameAvailable();
    bool focusUv(float x,float y,float& u,float& v) const;
    void cameraRotation(int degrees) { rotation_.store(degrees); redraw(); }
    void params(float intensity,float ev,float temp,int aspect,bool mirror,bool before);
    void preset(std::string path,bool prefetch);
    void previewTiles(std::vector<PreviewTile> tiles,int clipLeft,int clipRight);
    // Stable from successful start until shutdown. Join sharing workers before destruction.
    const EglCore& eglCore() const { return egl_; }
private:
    void run();
    bool initialize();
    void releaseInput();
    void post(std::function<void()> task);
    void sync(std::function<void()> task);
    void wake();
    void redraw();
    void renderFrame(bool acquire,bool force);
    // One GL writer. Readers on CameraThread take a coherent copy without stalling a draw.
    using FocusMap=std::array<float,10>;
    FocusMap previousMap_{};
    std::array<std::atomic<float>,10> visibleMap_{};
    std::atomic<unsigned> mapVersion_{0};
    void publishMap(const FocusMap&);
    EglCore egl_;
    LutCache lut_;
    std::vector<PreviewTile> tiles_;
    int clipLeft_=0,clipRight_=0;
    std::string cacheDir_;
    GLuint oes_=0,program_=0;
    struct {
        GLint matrix,crop,ev,temp,intensity,aspect,tone,vignette,grain,seed,origin;
    } uniforms_{};
    Input input_{nullptr,ASurfaceTexture_release};
    int sourceWidth_=1,sourceHeight_=1;
    uint32_t seed_=0;
    int64_t timestamp_=0;
    float matrix_[16]{};
    bool hasImage_=false,pollInput_=false,paused_=false,stop_=false;
    std::atomic<uint64_t> size_{0};
    std::atomic<float> intensity_{1},ev_{0},temp_{0};
    std::atomic<int> mode_{0},rotation_{-1};
    std::atomic<bool> mirror_{false},before_{false},dirty_{false},frame_{false};
    std::mutex mutex_;
    std::deque<std::function<void()>> commands_;
    int signal_=-1;
    std::thread thread_;
};
}

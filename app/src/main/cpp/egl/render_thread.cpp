#include "render_thread.h"
#include "gl/shader_cache.h"
#include <GLES2/gl2ext.h>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

namespace presetcam {
static_assert(std::atomic<float>::is_always_lock_free && std::atomic<bool>::is_always_lock_free &&
              std::atomic<int>::is_always_lock_free && std::atomic<uint64_t>::is_always_lock_free);

bool RenderThread::start() {
    signal_=eventfd(0,EFD_CLOEXEC|EFD_NONBLOCK);
    if (signal_<0) return false;
    thread_=std::thread(&RenderThread::run,this);
    bool ok=false;
    sync([&]{ok=initialize();});
    return ok;
}
RenderThread::~RenderThread() {
    if (thread_.joinable()) {
        post([this]{stop_=true;});
        thread_.join();
    }
    if (signal_>=0) close(signal_);
}
void RenderThread::wake() {
    uint64_t one=1;
    while (write(signal_,&one,sizeof(one))<0 && errno==EINTR) {}
}
void RenderThread::post(std::function<void()> task) {
    { std::lock_guard lock(mutex_); commands_.push_back(std::move(task)); }
    wake();
}
void RenderThread::sync(std::function<void()> task) {
    std::mutex mutex;
    std::condition_variable completed;
    bool done=false;
    std::unique_lock lock(mutex);
    post([&]{
        task();
        std::lock_guard finish(mutex);
        done=true;
        completed.notify_one();
    });
    completed.wait(lock,[&]{return done;});
}
bool RenderThread::initialize() {
    if (!egl_.initialize()) return false;
    program_=previewProgram(cacheDir_);
    if (!program_ || !lut_.initialize()) return false;
    auto loc=[&](const char* name){return glGetUniformLocation(program_,name);};
    uniforms_={loc("uTexMatrix"),loc("uCrop"),loc("uEvDelta"),loc("uTempDelta"),loc("uIntensity"),
               loc("uAspect"),loc("uTone"),loc("uVignette"),loc("uGrain"),loc("uFrameSeed"),loc("uOrigin")};
    glUseProgram(program_);
    glUniform1i(loc("uCameraTex"),0);
    glUniform1i(loc("uLutTex"),1);
    glDisable(GL_DITHER);
    glGenTextures(1,&oes_); // Reserve an unused name for ASurfaceTexture_attachToGLContext.
    return oes_ && glGetError()==GL_NO_ERROR;
}
void RenderThread::run() {
    pollfd fd{signal_,POLLIN,0};
    bool queued=false;
    while (!stop_) {
        bool polling=pollInput_ && input_ && !paused_ && egl_.drawable();
        int status=poll(&fd,1,queued ? 0 : polling ? 8 : -1);
        if (status<0) continue;
        if (fd.revents&POLLIN) {
            uint64_t count;
            while (read(signal_,&count,sizeof(count))<0 && errno==EINTR) {}
        }
        std::function<void()> task;
        {
            std::lock_guard lock(mutex_);
            if (!commands_.empty()) {
                task=std::move(commands_.front());
                commands_.pop_front();
            }
            queued=!commands_.empty();
        }
        if (task) task();
        if (stop_ || paused_ || !egl_.drawable() || !input_) continue;
        bool acquire=frame_.exchange(false) || pollInput_;
        bool force=dirty_.exchange(false);
        if (acquire || force) renderFrame(acquire,force);
    }
    releaseInput();
    if (egl_.current() && !egl_.lost()) {
        glDeleteTextures(1,&oes_);
        lut_.destroy();
        for (const auto& tile : tiles_) glDeleteTextures(1,&tile.texture);
        glDeleteProgram(program_);
    }
    egl_.detach();
    egl_.shutdown();
}
int RenderThread::attach(Window window,int w,int h) {
    int result=-1;
    sync([&]{
        if (w>0 && h>0 && egl_.attach(std::move(window))) {
            resize(w,h);
            result=static_cast<int>(oes_);
        }
    });
    return result;
}
void RenderThread::resize(int w,int h) {
    size_.store((uint64_t(std::max(0,w))<<32)|uint32_t(std::max(0,h)));
    redraw();
}
void RenderThread::detach() { sync([&]{egl_.detach(); publishMap({});}); }
void RenderThread::pause(bool value) { post([this,value]{paused_=value; redraw();}); }
void RenderThread::releaseInput() {
    if (input_ && egl_.current() && !egl_.lost()) ASurfaceTexture_detachFromGLContext(input_.get());
    publishMap({});
    input_.reset();
    hasImage_=false;
}
bool RenderThread::setInput(Input input,int width,int height,bool nativePolling) {
    bool ok=false;
    sync([&]{
        releaseInput();
        if (!input) { ok=true; return; }
        if (width<=0 || height<=0 || !egl_.current() || egl_.lost()) return;
        glActiveTexture(GL_TEXTURE0);
        if (ASurfaceTexture_attachToGLContext(input.get(),oes_)!=0) return;
        input_=std::move(input);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES,oes_);
        for (auto filter : {GL_TEXTURE_MIN_FILTER,GL_TEXTURE_MAG_FILTER})
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES,filter,GL_LINEAR);
        for (auto wrap : {GL_TEXTURE_WRAP_S,GL_TEXTURE_WRAP_T})
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES,wrap,GL_CLAMP_TO_EDGE);
        ok=glGetError()==GL_NO_ERROR;
        if (!ok) { releaseInput(); return; }
        sourceWidth_=width;
        sourceHeight_=height;
        pollInput_=nativePolling;
        notifyFrameAvailable();
    });
    return ok;
}
void RenderThread::notifyFrameAvailable() { if (!frame_.exchange(true)) wake(); }
void RenderThread::redraw() { if (!dirty_.exchange(true)) wake(); }
void RenderThread::params(float intensity,float ev,float temp,int aspect,bool mirror,bool before) {
    intensity_.store(std::isfinite(intensity) ? std::clamp(intensity,0.f,1.f) : 0.f);
    ev_.store(std::isfinite(ev) ? std::clamp(ev,-8.f,8.f) : 0.f);
    temp_.store(std::isfinite(temp) ? std::clamp(temp,-1.f,1.f) : 0.f);
    mode_.store(aspect);
    mirror_.store(mirror);
    before_.store(before);
    redraw();
}
void RenderThread::preset(std::string path,bool prefetch) {
    post([this,path=std::move(path),prefetch]{
        if (!egl_.current() || egl_.lost()) return;
        if (prefetch) lut_.prefetch(path);
        else { lut_.select(path); redraw(); }
    });
}
void RenderThread::previewTiles(std::vector<PreviewTile> tiles,int clipLeft,int clipRight) {
    post([this,tiles=std::move(tiles),clipLeft,clipRight]() mutable {
        if (!egl_.current() || egl_.lost()) return;
        for (auto& tile : tiles) {
            if (tile.path.empty()) continue;
            auto old=std::find_if(tiles_.begin(),tiles_.end(),[&](const auto& entry) {
                return entry.path==tile.path && entry.texture;
            });
            if (old!=tiles_.end()) {
                tile.texture=std::exchange(old->texture,0);
                tile.header=old->header;
            } else tile.texture=loadPreviewLut(tile.path,tile.header);
        }
        for (const auto& old : tiles_) if (old.texture) glDeleteTextures(1,&old.texture);
        tiles_=std::move(tiles);
        clipLeft_=clipLeft;
        clipRight_=clipRight;
        redraw();
    });
}
void RenderThread::publishMap(const FocusMap& map) {
    if (map==previousMap_) return;
    previousMap_=map;
    ++mapVersion_;
    for (size_t i=0;i<map.size();++i) visibleMap_[i].store(map[i]);
    ++mapVersion_;
}
bool RenderThread::focusUv(float x,float y,float& u,float& v) const {
    FocusMap map;
    unsigned version;
    do {
        version=mapVersion_.load();
        for (size_t i=0;i<map.size();++i) map[i]=visibleMap_[i].load();
    } while ((version&1) || version!=mapVersion_.load());
    if (map[2]<=0 || map[3]<=0) return false;
    float px=(x-map[0])/map[2],py=1.f-(y-map[1])/map[3];
    if (px<0 || px>1 || py<0 || py>1) return false;
    u=map[4]*px+map[5]*py+map[6];
    v=map[7]*px+map[8]*py+map[9];
    return true;
}
void RenderThread::renderFrame(bool acquire,bool force) {
    const uint64_t size=size_.load();
    int width=int(size>>32),height=int(uint32_t(size));
    if (!width || !height) return;
    glActiveTexture(GL_TEXTURE0);
    if (acquire && ASurfaceTexture_updateTexImage(input_.get())==0) {
        auto timestamp=ASurfaceTexture_getTimestamp(input_.get());
        if (timestamp>0 && (!hasImage_ || timestamp!=timestamp_)) {
            timestamp_=timestamp;
            ASurfaceTexture_getTransformMatrix(input_.get(),matrix_);
            hasImage_=true;
            force=true;
            ++seed_;
        }
    }
    if (!force || !hasImage_) return;
    float aspect=targetAspect(mode_.load(),height>width);
    int vw=std::max(1,int(std::min(float(width),height*aspect)));
    int vh=std::max(1,int(std::min(float(height),width/aspect)));
    glClearColor(0,0,0,1);
    glClear(GL_COLOR_BUFFER_BIT);
    const float* transform=matrix_;
    float camera[16]{};
    const int rotation=rotation_.load();
    if (rotation>=0) {
        // BufferQueue's matrix includes crop, implicit rotation, flip and sometimes front mirroring.
        // Retain its valid sampling rectangle and explicitly orient raw sensor pixels exactly once.
        const float w=std::abs(matrix_[0])+std::abs(matrix_[4]);
        const float h=std::abs(matrix_[1])+std::abs(matrix_[5]);
        const float left=matrix_[12]+std::min(0.f,matrix_[0])+std::min(0.f,matrix_[4]);
        const float top=matrix_[13]+std::min(0.f,matrix_[1])+std::min(0.f,matrix_[5]);
        camera[10]=camera[15]=1;
        switch (rotation) {
            case 90: camera[4]=-w; camera[1]=-h; break;
            case 180: camera[0]=-w; camera[5]=h; break;
            case 270: camera[4]=w; camera[1]=h; break;
            default: camera[0]=w; camera[5]=-h; break;
        }
        camera[12]=left+(w-camera[0]-camera[4])*.5f;
        camera[13]=top+(h-camera[1]-camera[5])*.5f;
        transform=camera;
    }
    float sx=std::hypot(sourceWidth_*transform[0],sourceHeight_*transform[1]);
    float sy=std::hypot(sourceWidth_*transform[4],sourceHeight_*transform[5]);
    auto crop=centerCrop(sy>0 && sx>0 ? sx/sy : aspect,aspect,mirror_.load());
    bool before=before_.load();
    const auto& u=uniforms_;
    glBindTexture(GL_TEXTURE_EXTERNAL_OES,oes_);
    glActiveTexture(GL_TEXTURE1);
    glUniformMatrix4fv(u.matrix,1,GL_FALSE,transform);
    glUniform1f(u.ev,before ? 0.f : ev_.load());
    glUniform1f(u.temp,before ? 0.f : temp_.load());
    glUniform1ui(u.seed,seed_);
    auto draw=[&](int x,int y,int w,int h,float ratio,Crop uv,GLuint texture,const PlutHeader& p,float amount) {
        glViewport(x,y,w,h);
        glBindTexture(GL_TEXTURE_3D,texture);
        glUniform2i(u.origin,x,y);
        glUniform2f(u.crop,uv.x,uv.y);
        glUniform1f(u.aspect,ratio);
        glUniform1f(u.intensity,amount);
        bool tone=p.flags&PLUT_FLAG_TONE_APPROX;
        glUniform2f(u.tone,tone ? p.highlightsApprox : 0.f,tone ? p.shadowsApprox : 0.f);
        glUniform2f(u.vignette,p.flags&PLUT_FLAG_VIGNETTE ? p.vignetteAmount : 0.f,p.vignetteMidpoint);
        glUniform2f(u.grain,p.flags&PLUT_FLAG_GRAIN ? p.grainAmount : 0.f,p.grainSize);
        glDrawArrays(GL_TRIANGLES,0,3);
    };
    draw((width-vw)/2,(height-vh)/2,vw,vh,aspect,crop,lut_.texture(),lut_.header(),
         before || lut_.identity() ? 0.f : intensity_.load());
    if (!tiles_.empty()) {
        glEnable(GL_SCISSOR_TEST);
        glScissor(clipLeft_,0,clipRight_-clipLeft_,height);
        glUniform1f(u.ev,ev_.load());
        glUniform1f(u.temp,temp_.load());
        for (const auto& tile : tiles_) {
            float ratio=float(tile.width)/tile.height;
            auto uv=centerCrop(sy>0 && sx>0 ? sx/sy : ratio,ratio,mirror_.load());
            draw(tile.x,height-tile.top-tile.height,tile.width,tile.height,ratio,uv,
                 tile.texture ? tile.texture : lut_.texture(),tile.header,tile.texture ? 1.f : 0.f);
        }
        glDisable(GL_SCISSOR_TEST);
    }
    if (!egl_.present() || rotation<0) { publishMap({}); return; }
    // Cache the actual displayed viewport and uTexMatrix * centerCrop for tap metering.
    float tx=.5f*(1-crop.x),ty=.5f*(1-crop.y);
    publishMap({float((width-vw)/2)/width,float(height-vh-(height-vh)/2)/height,
                float(vw)/width,float(vh)/height,
                transform[0]*crop.x,transform[4]*crop.y,transform[12]+transform[0]*tx+transform[4]*ty,
                transform[1]*crop.x,transform[5]*crop.y,transform[13]+transform[1]*tx+transform[5]*ty});
}
}

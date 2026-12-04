#pragma once
#include "jpeg.h"
#include <android/hardware_buffer.h>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <cstdint>

namespace presetcam {
struct Plane { const uint8_t* bytes{}; int64_t capacity{}; int row{},pixel{}; };
struct CaptureFrame {
    AHardwareBuffer* input{};
    Plane planes[3]{};
    int width{},height{},rotation{},aspect{},quality{},dataSpace{};
    int cropX{},cropY{},cropW{},cropH{};
    bool mirror{},full{};
    std::string path;
    float intensity{},ev{},temp{};
};
class CaptureThread {
public:
    CaptureThread();
    ~CaptureThread();
    bool process(const CaptureFrame& frame,Jpeg& jpeg);
private:
    void run();
    std::mutex mutex_,submission_;
    std::condition_variable signal_;
    const CaptureFrame* frame_=nullptr;
    Jpeg* jpeg_=nullptr;
    bool stop_=false,ok_=false;
    std::thread worker_;
};
}

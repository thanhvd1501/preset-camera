#include "shader_cache.h"
#include "shaders.h"
#include "renderer_policy.h"
#include "cache/storage.h"
#include <android/log.h>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string_view>
#include <vector>

namespace presetcam {
namespace {
constexpr size_t binaryLimit=16u<<20;
struct BinaryHeader { uint64_t key; uint32_t format,length; };
static_assert(sizeof(BinaryHeader)==16);
GLuint compile(GLenum stage,const char* source) {
    GLuint id=glCreateShader(stage);
    if (!id) return 0;
    glShaderSource(id,1,&source,nullptr);
    glCompileShader(id);
    GLint ok=0;
    glGetShaderiv(id,GL_COMPILE_STATUS,&ok);
    if (ok) return id;
    char log[1024]{};
    glGetShaderInfoLog(id,sizeof(log),nullptr,log);
    __android_log_print(ANDROID_LOG_ERROR,"PresetCam","Shader: %s",log);
    glDeleteShader(id);
    return 0;
}
bool linked(GLuint id) {
    GLint ok=0;
    glGetProgramiv(id,GL_LINK_STATUS,&ok);
    return ok!=0;
}
std::string_view driver(GLenum key) {
    auto value=reinterpret_cast<const char*>(glGetString(key));
    return value ? value : "";
}
}
GLuint captureProgram(const char* vertex,const std::string& fragment) {
    GLuint vs=compile(GL_VERTEX_SHADER,vertex);
    GLuint fs=compile(GL_FRAGMENT_SHADER,fragment.c_str());
    GLuint program=0;
    if (vs && fs) {
        program=glCreateProgram();
        glAttachShader(program,vs);
        glAttachShader(program,fs);
        glLinkProgram(program);
        if (!linked(program)) { glDeleteProgram(program); program=0; }
    }
    glDeleteShader(vs);
    glDeleteShader(fs);
    return program;
}
GLuint previewProgram(const std::string& cacheDir) {
    const std::string fragment=std::string(shaders::previewHeader)+shaders::colorCore+shaders::previewMain;
    GLint count=0;
    glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS,&count);
    std::vector<GLint> formats(count);
    if (count) glGetIntegerv(GL_PROGRAM_BINARY_FORMATS,formats.data());
    auto keyFor=[&](GLenum format) {
        return shaderKey(shaders::vertex,fragment,driver(GL_VENDOR),driver(GL_RENDERER),driver(GL_VERSION),format);
    };
    auto pathFor=[&](uint64_t key) {
        return fs::u8path(cacheDir)/("preset_shader_"+std::to_string(key)+".bin");
    };
    GLuint id=glCreateProgram();
    if (!id) return 0;
    for (auto format : formats) {
        if (cacheDir.empty()) break;
        auto key=keyFor(format);
        if (mapped(pathFor(key),binaryLimit+sizeof(BinaryHeader),[&](View bytes){
            BinaryHeader h{};
            if (bytes.size()<=sizeof(h)) return false;
            std::memcpy(&h,bytes.data(),sizeof(h));
            if (h.key!=key || h.format!=GLuint(format) || h.length!=bytes.size()-sizeof(h)) return false;
            glProgramBinary(id,h.format,bytes.data()+sizeof(h),h.length);
            GLenum error=glGetError();
            return error==GL_NO_ERROR && linked(id);
        })) {
            __android_log_write(ANDROID_LOG_INFO,"PresetCam","Loaded preview binary");
            return id;
        }
    }
    GLuint vert=compile(GL_VERTEX_SHADER,shaders::vertex);
    GLuint frag=compile(GL_FRAGMENT_SHADER,fragment.c_str());
    if (vert && frag) {
        glAttachShader(id,vert);
        glAttachShader(id,frag);
        if (count) glProgramParameteri(id,GL_PROGRAM_BINARY_RETRIEVABLE_HINT,GL_TRUE);
        glLinkProgram(id);
    }
    glDeleteShader(vert);
    glDeleteShader(frag);
    if (!vert || !frag || !linked(id)) {
        char log[1024]{};
        glGetProgramInfoLog(id,sizeof(log),nullptr,log);
        __android_log_print(ANDROID_LOG_ERROR,"PresetCam","Preview link: %s",log);
        glDeleteProgram(id);
        return 0;
    }
    GLint length=0;
    if (count && !cacheDir.empty()) glGetProgramiv(id,GL_PROGRAM_BINARY_LENGTH,&length);
    if (length>0 && size_t(length)<=binaryLimit) {
        Bytes bytes(sizeof(BinaryHeader)+length);
        GLenum format=0;
        GLsizei written=0;
        glGetProgramBinary(id,length,&written,&format,bytes.data()+sizeof(BinaryHeader));
        if (glGetError()==GL_NO_ERROR && written>0 && written<=length) {
            BinaryHeader h{keyFor(format),format,uint32_t(written)};
            std::memcpy(bytes.data(),&h,sizeof(h));
            bytes.resize(sizeof(h)+written);
            static std::mutex writers;
            std::lock_guard lock(writers);
            if (atomicWrite(pathFor(h.key),bytes))
                __android_log_write(ANDROID_LOG_INFO,"PresetCam","Saved preview binary");
        }
    }
    return id;
}
}

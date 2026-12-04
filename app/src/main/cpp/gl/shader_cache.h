#pragma once
#include <GLES3/gl3.h>
#include <string>
namespace presetcam {
GLuint captureProgram(const char* vertex,const std::string& fragment);
GLuint previewProgram(const std::string& cacheDir);
}

#pragma once
#include "hardware_capture.h"
#include "capture_policy.h"
#include <GLES3/gl3.h>
#include <vector>

namespace presetcam {
bool uploadPlanes(const CaptureFrame& f,Size out,Tile tile,GLuint program,
                  const GLuint* textures,std::vector<uint8_t>& scratch);
}

#pragma once
namespace presetcam::shaders {
inline constexpr char vertex[]=R"(#version 300 es
precision highp float;
uniform mat4 uTexMatrix;
uniform vec2 uCrop;
out vec2 vTexCoord;
out vec2 vNormCoord;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(2.0*p-1.0, 0.0, 1.0);
    vNormCoord = p;
    vec2 uv = 0.5 + (p-0.5)*uCrop;
    vTexCoord = (uTexMatrix*vec4(uv,0.0,1.0)).xy;
}
)";
inline constexpr char previewHeader[]=R"(#version 300 es
#extension GL_OES_EGL_image_external_essl3 : require
precision highp float;
precision highp int;
precision mediump sampler3D;
uniform highp samplerExternalOES uCameraTex;
in vec2 vTexCoord;
in vec2 vNormCoord;
uniform highp ivec2 uOrigin;
out vec4 fragColor;
)";
// Input adapters supply RGB, normalized output coordinates and integer pixel coordinates.
inline constexpr char colorCore[]=R"(
uniform sampler3D uLutTex;
uniform float uEvDelta, uTempDelta, uIntensity, uAspect;
uniform vec2 uTone, uVignette, uGrain;
uniform uint uFrameSeed;

float noise(uvec2 pixel, uint seed) {
    uint h = pixel.x*1597334677u ^ pixel.y*3812015801u ^ seed;
    h ^= h >> 16u;
    h *= 2246822519u;
    h ^= h >> 13u;
    h *= 3266489917u;
    h ^= h >> 16u;
    return float(h >> 8u) / 16777216.0;
}
vec3 grade(vec3 rgb, vec2 uv, uvec2 pixel) {
    vec3 base = clamp(rgb*exp2(uEvDelta)*vec3(1.0+0.12*uTempDelta,1.0,1.0-0.12*uTempDelta),0.0,1.0);
    const vec3 weights = vec3(0.2126,0.7152,0.0722);
    float lum = dot(base,weights);
    float tone = dot(uTone,pow(clamp(vec2(lum,1.0-lum),0.0,1.0),vec2(2.2)));
    vec3 color = clamp(base + 4.0*base*(1.0-base)*tone*uIntensity,0.0,1.0);
    vec3 graded = texture(uLutTex,(color*32.0+0.5)/33.0).rgb;
    color = mix(color,graded,uIntensity);
    vec2 axes = vec2(uAspect,1.0);
    float radius = length((2.0*uv-1.0)*axes)/length(axes);
    float edge = smoothstep(min(uVignette.y,0.9999),1.0,radius);
    float amount = uVignette.x*uIntensity*edge;
    color = mix(color,vec3(step(0.0,amount)),abs(amount));
    if (uGrain.x*uIntensity > 0.0) {
        uvec2 cell = uvec2(vec2(pixel)/(1.0+3.0*uGrain.y));
        float l = dot(color,weights);
        color += (noise(cell,uFrameSeed)-0.5)*0.06*uGrain.x*uIntensity*4.0*l*(1.0-l);
    }
    float dither = (noise(pixel,12345u)+noise(pixel,67891u)-1.0)/255.0;
    return clamp(color+dither,0.0,1.0);
}
)";
inline constexpr char captureVertex[]=R"(#version 300 es
precision highp float;
uniform vec2 uTileOffset,uTileScale;
out vec2 globalUV;
void main() {
    vec2 p=vec2(float((gl_VertexID << 1) & 2),float(gl_VertexID & 2));
    gl_Position=vec4(2.0*p-1.0,0.0,1.0);
    globalUV=uTileOffset+p*uTileScale;
}
)";
inline constexpr char captureHeader[]=R"(
precision highp float;
precision highp int;
precision mediump sampler3D;
in vec2 globalUV;
out vec4 fragColor;
uniform ivec2 uSource,uOutput,uBufferSize,uCropOrigin;
uniform int uRotation,uMirror;
#ifdef PLANES
uniform sampler2D uY,uU,uV;
uniform ivec2 uPlaneOrigin[3];
uniform vec4 uConversion;
#else
uniform highp samplerExternalOES uCameraTex;
#endif
)";
inline constexpr char captureMain[]=R"(
void main() {
    // FBO row zero is the first JPEG scanline. Coordinates here are top-left.
    ivec2 pixel=clamp(ivec2(globalUV*vec2(uOutput)),ivec2(0),uOutput-1);
    ivec2 oriented=(uRotation%180==0) ? uSource : uSource.yx;
    ivec2 p=pixel;
    if (uMirror!=0) p.x=uOutput.x-1-p.x;
    p+=(oriented-uOutput)/2;
    ivec2 src=p;
    if (uRotation==90) src=ivec2(p.y,uSource.y-1-p.x);
    if (uRotation==180) src=uSource-1-p;
    if (uRotation==270) src=ivec2(uSource.x-1-p.y,p.x);
    src+=uCropOrigin;
#ifdef PLANES
    float y=texelFetch(uY,src-uPlaneOrigin[0],0).r;
    vec2 c=(vec2(src)+0.5)*0.5;
    float cb=texture(uU,(c-vec2(uPlaneOrigin[1]))/vec2(textureSize(uU,0))).r;
    float cr=texture(uV,(c-vec2(uPlaneOrigin[2]))/vec2(textureSize(uV,0))).r;
    y=(y-uConversion.x)*uConversion.y;
    vec2 uv=(vec2(cb,cr)-128.0/255.0)*uConversion.z;
    vec2 krkb=mix(vec2(.299,.114),vec2(.2126,.0722),uConversion.w);
    float r=y+2.0*(1.0-krkb.x)*uv.y;
    float b=y+2.0*(1.0-krkb.y)*uv.x;
    vec3 rgb=vec3(r,(y-krkb.x*r-krkb.y*b)/(1.0-krkb.x-krkb.y),b);
#else
    vec3 rgb=texture(uCameraTex,(vec2(src)+0.5)/vec2(uBufferSize)).rgb;
#endif
    fragColor=vec4(grade(rgb,globalUV,uvec2(pixel.x,uOutput.y-1-pixel.y)),1.0);
}
)";
inline constexpr char previewMain[]=R"(
void main() {
    uvec2 pixel = uvec2(ivec2(gl_FragCoord.xy)-uOrigin);
    fragColor = vec4(grade(texture(uCameraTex,vTexCoord).rgb,vNormCoord,pixel),1.0);
}
)";
}

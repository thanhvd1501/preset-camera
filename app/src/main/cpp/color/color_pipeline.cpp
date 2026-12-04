#include "color_pipeline.h"


namespace presetcam {
CurveTable spline(std::vector<Point> points) {
    for (auto& point:points) for (auto& v:point) v=std::round(std::clamp(v,0.f,255.f));
    std::stable_sort(points.begin(),points.end(),[](auto a,auto b){return a[0]<b[0];});
    points.erase(std::unique(points.begin(),points.end(),[](auto a,auto b){return a[0]==b[0];}),points.end());
    if (points.empty() || points.front()[0]>0) points.insert(points.begin(),{0,0});
    if (points.back()[0]<255) points.push_back({255,255});
    const size_t count=points.size();
    std::vector<float> slopes(count-1), tangent(count);
    for (size_t i=0;i+1<count;++i)
        slopes[i]=(points[i+1][1]-points[i][1])/(points[i+1][0]-points[i][0]);
    tangent.front()=slopes.front(); tangent.back()=slopes.back();
    for (size_t i=1;i+1<count;++i)
        tangent[i]=slopes[i-1]*slopes[i]<=0 ? 0 : .5f*(slopes[i-1]+slopes[i]);
    for (size_t i=0;i+1<count;++i) {
        if (!slopes[i]) { tangent[i]=tangent[i+1]=0; continue; }
        float norm=std::hypot(tangent[i]/slopes[i],tangent[i+1]/slopes[i]);
        if (norm>3) { tangent[i]*=3/norm; tangent[i+1]*=3/norm; }
    }
    CurveTable result;
    size_t i=0;
    for (int x=0;x<256;++x) {
        while (i+2<count && x>points[i+1][0]) ++i;
        float dx=points[i+1][0]-points[i][0], t=(x-points[i][0])/dx, u=1-t;
        result[x]=unit(((1+2*t)*u*u*points[i][1]+t*u*u*dx*tangent[i]+
                    t*t*(3-2*t)*points[i+1][1]-t*t*u*dx*tangent[i+1])/255);
    }
    return result;
}
float linearize(float v) { return v<=.04045f ? v/12.92f : std::pow((v+.055f)/1.055f,2.4f); }
namespace {
const std::array<float,4097>& encodingTable() {
    // Interpolate the sRGB OETF, avoiding three pow calls per voxel.
    static const auto encoded=[] {
        std::array<float,4097> values{};
        for (size_t i=0;i<values.size();++i) {
            float linear=i/4096.f;
            values[i]=linear<=.0031308f ? 12.92f*linear : 1.055f*std::pow(linear,1/2.4f)-.055f;
        }
        return values;
    }();
    return encoded;
}
float luma(RGB v) { return .2126f*v[0]+.7152f*v[1]+.0722f*v[2]; }
float smooth(float x) { x=unit(x); return x*x*(3-2*x); }
template<size_t N>
float sample(const std::array<float,N>& table,float x) {
    float pos=unit(x)*float(N-1);
    int i=std::min(int(N)-2,int(pos));
    return std::lerp(table[i],table[i+1],pos-i);
}
struct Hsl { float h,s,l; };
Hsl toHsl(RGB v) {
    auto [lo,hi]=std::minmax_element(v.begin(),v.end());
    float d=*hi-*lo, l=(*hi+*lo)*.5f;
    if (d<=1e-7f) return {0,0,l};
    float h=*hi==v[0] ? (v[1]-v[2])/d : *hi==v[1] ? 2+(v[2]-v[0])/d : 4+(v[0]-v[1])/d;
    return {h<0 ? h*60+360 : h*60,unit(d/std::max(1e-7f,1-std::abs(2*l-1))),l};
}
RGB fromHsl(Hsl h) {
    RGB out;
    constexpr float offsets[]{0,8,4};
    for (int c=0;c<3;++c) {
        float k=std::fmod(h.h/30+offsets[c]+12,12.f);
        out[c]=h.l-h.s*std::min(h.l,1-h.l)*std::clamp(std::min(k-3,9-k),-1.f,1.f);
    }
    return out;
}
struct Bands { int left,right; float t; };
Bands bands(float h) {
    constexpr float centers[]{0,30,60,120,180,225,275,315,360};
    int i=0;
    while (i<7 && h>centers[i+1]) ++i;
    return {i,(i+1)%8,smooth((h-centers[i])/(centers[i+1]-centers[i]))};
}
float mixBands(const std::array<float,8>& values,Bands b) {
    return std::lerp(values[b.left],values[b.right],b.t)*.01f;
}
}
Pipeline::Pipeline(const LightroomParams& params):p(params),oetf(encodingTable()) {
    for (int i=0;i<4;++i) {
        tables[i]=spline(p.curves[i]);
        hasTone|=!p.curves[i].empty() || p.parametric[i]!=0;
        Grade g=p.grade[i];
        if (i==0 || i==2) {
            if (!(p.gradePresent[i]&1)) g.hue=p.splitGrade[i/2].hue;
            if (!(p.gradePresent[i]&2)) g.sat=p.splitGrade[i/2].sat;
        }
        auto tint=fromHsl({g.hue,1,.5f});
        float y=luma(tint);
        for (int c=0;c<3;++c) gradeColor[i][c]=(tint[c]-y)*g.sat*.004f;
        gradeLum[i]=g.lum*.004f;
        hasGrade|=g.sat!=0 || g.lum!=0;
    }
    auto splits=p.splits;
    std::sort(splits.begin(),splits.end());
    float edges[]{0,splits[0]*.01f,splits[1]*.01f,splits[2]*.01f,1};
    auto master=tables[0];
    for (int i=0;i<256;++i) {
        float x=i/255.f;
        for (int z=0;z<4;++z) if (x>edges[z] && x<edges[z+1]) {
            float t=(x-edges[z])/(edges[z+1]-edges[z]);
            x+=p.parametric[z]*.01f*(edges[z+1]-edges[z])*t*(1-t);
            break;
        }
        tables[0][i]=sample(master,x);
    }
    for (int i=0;i<8;++i) hasHsl|=p.hue[i]!=0 || p.sat[i]!=0 || p.lum[i]!=0;
    hasCalibration=p.primaryHue!=RGB{} || p.primarySat!=RGB{} || p.shadowTint!=0;
    // Linear sRGB -> Bradford cone responses (Bradford * sRGB-to-XYZ), then back.
    constexpr float cone[3][3]={{.42273f,.49135f,.02736f},{.05570f,.96153f,.02318f},{.02138f,.08764f,.98051f}};
    constexpr float inv[3][3]={{2.5384f,-1.2935f,-.0402f},{-.146f,1.1166f,-.0223f},{-.0423f,-.0716f,1.0228f}};
    float t=std::clamp(p.temperature+p.incrementalTemperature,-100.f,100.f)*.003f;
    float m=std::clamp(p.tint+p.incrementalTint,-100.f,100.f)*.002f;
    RGB delta{t+m,-m,-t+m};
    float exposure=std::exp2(p.exposure);
    RGB white{};
    for (int i=0;i<3;++i) for (int j=0;j<3;++j) {
        float coeff=i==j ? 1.f : 0.f;
        for (int k=0;k<3;++k) coeff+=inv[i][k]*delta[k]*cone[k][j];
        wb[i][j]=coeff;
        white[i]+=coeff;
    }
    for (auto& row:wb) for (float& v:row) v*=exposure/luma(white);
}
RGB Pipeline::finish(RGB v) const {
    for (int c=0;c<3;++c) {
        float x=sample(oetf,v[c]);
        v[c]=hasTone ? sample(tables[c+1],sample(tables[0],x)) : x;
    }
    if (hasHsl) {
        auto h=toHsl(v);
        if (h.s>0) {
            auto b=bands(h.h);
            h.h+=mixBands(p.hue,b)*30;
            h.s=unit(h.s*(1+mixBands(p.sat,b)));
            h.l=unit(h.l+mixBands(p.lum,b)*h.s*std::min(h.l,1-h.l));
            v=fromHsl(h);
        }
    }
    if (hasGrade) {
        float y=luma(v), pivot=.5f+.003f*(p.hasBalance ? p.balance : p.splitBalance);
        float width=.12f+.0038f*p.blending;
        float w[]{1-smooth((y-pivot+width)/width),0,smooth((y-pivot)/width),1};
        w[1]=1-w[0]-w[2];
        for (int c=0;c<3;++c) {
            for (int z=0;z<4;++z) v[c]+=w[z]*(gradeColor[z][c]+gradeLum[z]);
            v[c]=unit(v[c]);
        }
    }
    if (p.grayscale || p.saturation || p.vibrance) {
        auto h=toHsl(v);
        if (p.grayscale) {
            float y=unit(luma(v)+mixBands(p.grayMixer,bands(h.h))*h.s*.5f);
            v={y,y,y};
        } else {
            float skin=smooth(1-std::abs(h.h-30)/36);
            h.s=unit(h.s*(1+.01f*p.saturation)*(1+.01f*p.vibrance*(1-h.s)*(1-.65f*skin)));
            v=fromHsl(h);
        }
    }
    if (hasCalibration) {
        RGB input=v;
        float y=luma(v);
        for (int c=0;c<3;++c) {
            float chroma=input[c]-y;
            v[c]+=chroma*p.primarySat[c]*.005f;
            float rotation=chroma*p.primaryHue[c]*.003f;
            v[(c+1)%3]+=rotation; v[(c+2)%3]-=rotation;
        }
        v[1]-=p.shadowTint*.001f*(1-y)*(1-y);
    }
    return v; // Curves and subsequent operations are already display encoded.
}
}

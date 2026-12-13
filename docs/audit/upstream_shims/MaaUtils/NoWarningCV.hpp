#pragma once
// Test-only subset needed by the selected unmodified upstream desktop sources.
// Uses maa-capture Image storage and conversion, not OpenCV binaries.
#include "maa-capture/Image.hpp"
#include <algorithm>
#include <atomic>
#include <cstring>
#define CV_8UC4 4
namespace cv {
struct Rect {
    int x=0, y=0, width=0, height=0;
    Rect(int x_,int y_,int w_,int h_) : x(x_),y(y_),width(w_),height(h_) {}
    bool empty() const { return width<=0 || height<=0; }
};
inline Rect operator&(const Rect& a,const Rect& b) {
    int x=std::max(a.x,b.x), y=std::max(a.y,b.y);
    int r=std::min(a.x+a.width,b.x+b.width), d=std::min(a.y+a.height,b.y+b.height);
    return {x,y,std::max(0,r-x),std::max(0,d-y)};
}
struct Vec4b { unsigned char value[4]; unsigned char operator[](int i) const { return value[i]; } };
struct Mat {
    mws::Image image;
    int rows=0, cols=0;
    unsigned char* data=nullptr;
    std::size_t step=0;
    Mat()=default;
    Mat(int h,int w,int channels) : Mat(mws::Image(h,w,channels)) {}
    Mat(int h,int w,int channels,void* pixels,std::size_t stride) : Mat(mws::Image::wrap(h,w,channels,pixels,stride)) {}
    explicit Mat(mws::Image value) : image(std::move(value)), rows(image.rows), cols(image.cols), data(image.data), step(image.step) {}
    bool empty() const { return image.empty(); }
    Mat clone() const { return Mat(image.clone()); }
    template <typename T> T* end() const { return reinterpret_cast<T*>(data+(rows-1)*step+cols*image.channels()); }
    Mat operator()(const Rect& r) const { return Mat(image.roi(r.x,r.y,r.width,r.height)); }
    void copyTo(Mat dest) const {
        if(rows!=dest.rows || cols!=dest.cols || image.channels()!=dest.image.channels()) throw std::runtime_error("audit ROI mismatch");
        for(int y=0;y<rows;++y) std::memcpy(dest.data+y*dest.step,data+y*step,std::size_t(cols)*image.channels());
    }
};
inline std::atomic<unsigned long long> audit_conversion_count{0};
inline constexpr int COLOR_BGRA2BGR=0;
inline void cvtColor(const Mat& src, Mat& dest, int code) {
    if(code!=COLOR_BGRA2BGR) throw std::runtime_error("unsupported audit conversion");
    ++audit_conversion_count;
    dest=Mat(mws::bgra_to_bgr(src.image));
}
}

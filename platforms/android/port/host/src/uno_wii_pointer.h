#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>

namespace uno::wii {
struct Point { float x{}, y{}; };
struct Frame { std::array<Point,4> dots{}; unsigned count{}; bool a{}, home{}; };
inline std::optional<Frame> Decode(std::span<const std::uint8_t> bytes) {
    if (bytes.empty()) return {};
    const auto id=bytes[0];
    const unsigned offset = id==0x36 ? 3u : 6u;
    const unsigned length = id==0x33 ? 12u : 10u;
    if ((id!=0x33 && id!=0x36 && id!=0x37) || bytes.size()<offset+length) return {};
    Frame f;
    f.a=(bytes[2]&0x08)!=0;
    f.home=(bytes[2]&0x80)!=0;
    const auto append=[&](unsigned x,unsigned y) {
        if (x<1024 && y<768) f.dots[f.count++]={float(x),float(y)};
    };
    if (id==0x33) {
        for (unsigned i=offset;i<offset+12;i+=3)
            append(bytes[i]|((bytes[i+2]&0x30)<<4), bytes[i+1]|((bytes[i+2]&0xC0)<<2));
    } else {
        for(unsigned i=offset;i<offset+10;i+=5) {
            const auto hi=bytes[i+2];
            append(bytes[i]|((hi&0x30)<<4),bytes[i+1]|((hi&0xC0)<<2));
            append(bytes[i+3]|((hi&0x03)<<8),bytes[i+4]|((hi&0x0C)<<6));
        }
    }
    return f;
}
struct Pointer { Point position; float roll{}; };
inline std::optional<Pointer> Aim(const Frame& frame, std::optional<Point> preferred = {}) {
    if (frame.count<2 || frame.count>frame.dots.size()) return {};
    float best=-1;
    std::optional<Pointer> answer;
    for (unsigned i=0;i<frame.count;++i) for(unsigned j=i+1;j<frame.count;++j) {
        auto a=frame.dots[i], b=frame.dots[j];
        if (a.x>b.x) std::swap(a,b);
        const float dx=b.x-a.x, dy=b.y-a.y;
        const float separation=std::hypot(dx,dy);
        if (separation<24 || separation>780) continue;
        const Point center{(a.x+b.x)*0.5f,(a.y+b.y)*0.5f};
        const float score=preferred ? 1000.0f-std::hypot(center.x-preferred->x, center.y-preferred->y)
                                    : separation;
        if (score<=best) continue;
        best=score;
        answer=Pointer{center,-std::atan2(dy,dx)};
    }
    return answer;
}
struct Calibration {
    Point top_left{900,90}, bottom_right{123,677};
    bool valid() const {
        return std::isfinite(top_left.x) && std::isfinite(top_left.y) &&
               std::isfinite(bottom_right.x) && std::isfinite(bottom_right.y) &&
               std::abs(top_left.x-bottom_right.x)>=100 &&
               std::abs(top_left.y-bottom_right.y)>=100;
    }
    Point Project(Point x) const {
        const Calibration defaults{};
        const auto& c=valid()?*this:defaults;
        return {std::clamp((x.x-c.top_left.x)/(c.bottom_right.x-c.top_left.x),0.0f,1.0f),
                std::clamp((x.y-c.top_left.y)/(c.bottom_right.y-c.top_left.y),0.0f,1.0f)};
    }
};
struct Tick {
    std::optional<Pointer> aim;
    bool captured_a{}, mouse_pressed{}, mouse_released{}, guide_pressed{};
};
// Call Clear() on focus/session loss and dispatch its release before discarding input.
class PointerState {
  public:
    Calibration calibration;
    Tick Clear() {
        const bool release=down_;
        aimed_.reset();
        last_a_=last_home_=true; // reconnecting with either button held must not execute it
        down_=captured_=false;
        return {{},false,false,release,false};
    }
    Tick Update(const Frame& frame, bool pointer_allowed=true, bool click_allowed=true) {
        aimed_=pointer_allowed ? Aim(frame, aimed_ ? std::optional(aimed_->position) : std::nullopt)
                              : std::nullopt;
        const bool guide=frame.home&&!last_home_;
        const bool pressed=frame.a&&!last_a_;
        last_home_=frame.home;
        last_a_=frame.a;
        const bool captured_this_tick=captured_ || (pressed && aimed_.has_value() && !guide && click_allowed);
        const bool click=pressed && aimed_ && !guide && click_allowed;
        const bool released=down_ && (!frame.a || !aimed_ || guide);
        if (click) down_=true;
        if (released) down_=false;
        captured_=frame.a && captured_this_tick;
        auto projected=aimed_;
        if(projected) projected->position=calibration.Project(projected->position);
        return {projected,captured_this_tick,click,released,guide};
    }
  private:
    std::optional<Pointer> aimed_;
    bool last_a_=true,last_home_=true,down_=false,captured_=false;
};
}

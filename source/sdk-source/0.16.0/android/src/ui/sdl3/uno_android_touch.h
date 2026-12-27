#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace rex::ui {
struct UnoTouchPoint { float x, y; };

class UnoAndroidTouch {
 public:
  enum class Phase { kDown, kMove, kUp, kCancel };
  std::optional<UnoTouchPoint> Feed(Phase phase, std::uint64_t device, std::uint64_t finger,
                                     float x, float y, int width, int height) {
    const Contact id{device,finger};
    auto end=contacts_.begin()+count_;
    const auto it=std::find_if(contacts_.begin(),end,[&](const Contact& c) { return c==id; });
    if (phase==Phase::kDown) {
      if (it!=end || count_>=contacts_.size()) {
        eligible_=false;
        return std::nullopt;
      }
      contacts_[count_++]=id;
      eligible_=count_==1 && Point(x,y,width,height).has_value();
      if (eligible_) {
        initial_=*Point(x,y,width,height);
        width_=width;
        height_=height;
      }
      return std::nullopt;
    }
    if (it==end) return std::nullopt;
    const auto p=Point(x,y,width,height);
    if (eligible_ && (!p || width!=width_ || height!=height_ ||
        std::hypot(p->x-initial_.x,p->y-initial_.y)>Slop(width,height))) eligible_=false;
    if (phase==Phase::kMove) return std::nullopt;
    const bool click=phase==Phase::kUp && eligible_ && count_==1 && p.has_value();
    if (it+1!=end) *it=*(end-1);
    --count_;
    eligible_=false;
    return click?p:std::nullopt;
  }
  void Reset() { count_=0; eligible_=false; }
 private:
  struct Contact {
    std::uint64_t device=0, finger=0;
    bool operator==(const Contact&) const = default;
  };
  static std::optional<UnoTouchPoint> Point(float x,float y,int w,int h) {
    if (w<=0 || h<=0 || !std::isfinite(x) || !std::isfinite(y) || x<0 || x>1 || y<0 || y>1)
      return std::nullopt;
    return UnoTouchPoint{std::clamp(x*float(w),0.0f,float(w-1)),
                         std::clamp(y*float(h),0.0f,float(h-1))};
  }
  static float Slop(int w,int h) { return std::clamp(std::min(w,h)*0.018f,7.0f,22.0f); }
  std::array<Contact,32> contacts_{};
  std::size_t count_=0;
  bool eligible_=false;
  UnoTouchPoint initial_{};
  int width_=0,height_=0;
};

class UnoAndroidTouchPulse {
 public:
  struct Event { bool down; UnoTouchPoint point; };
  std::optional<Event> Queue(UnoTouchPoint p, std::uint64_t ms) {
    // Mouse and guest gamepad state are polled, not edge-queued. A
    // simultaneous down/up dispatch can be invisible to both consumers.
    if (!held_ && !pending_ && ms>=gap_end_) return Begin(p,ms);
    if (!pending_) pending_=p;
    return std::nullopt;
  }
  std::optional<Event> Tick(std::uint64_t ms) {
    if (held_) {
      if (ms>=release_) {
        const auto event=Event{false,*held_};
        held_.reset();
        gap_end_=ms+40;
        return event;
      }
    } else if (pending_ && ms>=gap_end_) {
      const auto p=*pending_;
      pending_.reset();
      return Begin(p,ms);
    }
    return std::nullopt;
  }
  std::optional<Event> Cancel() {
    pending_.reset();
    gap_end_=0;
    if (!held_) return std::nullopt;
    const auto event=Event{false,*held_};
    held_.reset();
    return event;
  }
  bool Busy() const { return held_.has_value() || pending_.has_value(); }
 private:
  Event Begin(UnoTouchPoint p, std::uint64_t ms) {
    held_=p;
    release_=ms+64;
    return {true,p};
  }
  std::optional<UnoTouchPoint> held_,pending_;
  std::uint64_t release_=0,gap_end_=0;
};
}

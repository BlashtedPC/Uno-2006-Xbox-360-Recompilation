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
  struct Scroll { UnoTouchPoint point; float detents; };
  struct Swipe { std::int64_t owner; int delta; };
  std::optional<Scroll> TakeScroll() { auto s=scroll_; scroll_.reset(); return s; }
  std::optional<Swipe> TakeSwipe() { auto s=swipe_; swipe_.reset(); return s; }
  std::optional<UnoTouchPoint> Feed(Phase phase, std::uint64_t device, std::uint64_t finger,
                                     float x, float y, int width, int height, bool guide_scroll=false,
                                     std::int64_t swipe_owner=0) {
    scroll_.reset(); swipe_.reset();
    const Contact id{device,finger};
    auto end=contacts_.begin()+count_;
    const auto it=std::find_if(contacts_.begin(),end,[&](const Contact& c) { return c==id; });
    if (phase==Phase::kDown) {
      swipe_owner_=0; swipe_direction_=0;
      if (it!=end || count_>=contacts_.size()) {
        eligible_=false; drag_eligible_=false; dragging_=false;
        return std::nullopt;
      }
      contacts_[count_++]=id;
      eligible_=count_==1 && Point(x,y,width,height).has_value();
      drag_eligible_=eligible_ && guide_scroll; dragging_=false;
      if(drag_eligible_&&swipe_owner>0)swipe_owner_=swipe_owner;
      if (eligible_) {
        initial_=*Point(x,y,width,height); last_=initial_;
        width_=width;
        height_=height;
      }
      return std::nullopt;
    }
    if (it==end) return std::nullopt;
    const auto p=Point(x,y,width,height);
    if (eligible_ && (!p || width!=width_ || height!=height_ ||
        std::hypot(p->x-initial_.x,p->y-initial_.y)>Slop(width,height))) eligible_=false;
    if (!guide_scroll || !p || width!=width_ || height!=height_ || count_!=1 || phase==Phase::kCancel) {
      drag_eligible_=dragging_=false; swipe_owner_=0; swipe_direction_=0;
    }
    // A horizontal swipe belongs to exactly the same Guide blade lease
    // from down through release. A token change does not alter vertical scroll.
    if(swipe_owner_&&swipe_owner!=swipe_owner_){swipe_owner_=0;swipe_direction_=0;}
    if (phase==Phase::kMove) {
      if (drag_eligible_) {
        const float dx=p->x-initial_.x, dy=p->y-initial_.y;
        if (!dragging_ && std::hypot(dx,dy)>Slop(width,height)) {
          if (std::abs(dy)>std::abs(dx)*1.25f) {
            dragging_=true; swipe_owner_=0; swipe_direction_=0;
          } else {
            drag_eligible_=false;
            if(swipe_owner_&&std::abs(dx)>std::abs(dy)*1.25f)
              swipe_direction_=dx<0.f?1:-1; // swipe left reveals next blade
            else swipe_owner_=0;
          }
        }
        if (dragging_) {
          eligible_=false;
          const float step=(p->y-last_.y)/std::max(1.0f, std::min(width,height)*0.104f);
          if(step!=0.0f) scroll_=Scroll{initial_, std::clamp(step,-8.0f,8.0f)};
          last_=*p;
        }
      }
      return std::nullopt;
    }
    if(phase==Phase::kUp&&swipe_owner_&&p&&count_==1&&!dragging_){
      const float dx=p->x-initial_.x,dy=p->y-initial_.y;
      const int direction=dx<0.f?1:-1;
      const float threshold=std::max(48.f,std::min(width,height)*.08f);
      // Unclassified down/up can still be a coalesced horizontal gesture.
      if(std::abs(dx)>=threshold&&std::abs(dx)>std::abs(dy)*1.25f&&
          (swipe_direction_==direction||(!swipe_direction_&&drag_eligible_))){
        eligible_=false;swipe_=Swipe{swipe_owner_,direction};
      }
    }
    const bool click=phase==Phase::kUp && eligible_ && count_==1 && p.has_value();
    if (it+1!=end) *it=*(end-1);
    --count_;
    eligible_=false; drag_eligible_=false; dragging_=false;
    swipe_owner_=0;swipe_direction_=0;
    return click?p:std::nullopt;
  }
  void Reset() { count_=0; eligible_=false; drag_eligible_=false; dragging_=false; scroll_.reset();
    swipe_.reset();swipe_owner_=0;swipe_direction_=0; }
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
  UnoTouchPoint initial_{},last_{};
  bool drag_eligible_=false,dragging_=false;
  std::optional<Scroll> scroll_;
  std::optional<Swipe> swipe_;
  std::int64_t swipe_owner_=0;
  int swipe_direction_=0;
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

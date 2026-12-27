#pragma once
#include <array>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
namespace uno::perf {
using Clock=std::chrono::steady_clock;
struct MatchWindow {
 struct Receipt {double seconds=0,guest_fps=0,overlay_fps=0,max_ms=0,p95_upper_ms=0;unsigned intervals=0,over50=0,over100=0;};
 void Reset(){active_=false;bins_={};intervals_=over50_=over100_=0;max_ms_=0;}
 std::optional<Receipt> Observe(bool active,Clock::time_point now,uint64_t guest_frames) {
  if(!active){Reset();return {};}
  if(!active_||guest_frames<last_guest_||now<last_){Start(now,guest_frames);return {};}
  const double ms=std::chrono::duration<double,std::milli>(now-last_).count();
  // A genuinely stalled active match must remain measurable. The caller
  // resets the window on a focus/runtime transition instead of hiding gaps.
  last_=now;last_guest_=guest_frames;
  if(ms>0.0){++intervals_;max_ms_=std::max(max_ms_,ms);over50_+=ms>=50.0;over100_+=ms>=100.0;++bins_[static_cast<size_t>(std::min(40.0,ms/5.0))];}
  const double elapsed=std::chrono::duration<double>(now-first_).count();
  if(elapsed<30.0)return {};
  const auto target=(uint64_t(intervals_)*95u+99u)/100u;unsigned sum=0;size_t p95=0;
  for(;p95<bins_.size();++p95){sum+=bins_[p95];if(sum>=target)break;}
  // The last histogram bin represents *all* intervals >= 200 ms.
  // Its upper bound is the actual maximum, not a misleading 205 ms cap.
  const double upper=p95>=bins_.size()-1?max_ms_:(double(p95)+1.0)*5.0;
  Receipt out{elapsed, double(guest_frames-first_guest_)/elapsed, double(intervals_)/elapsed,
              max_ms_,upper,intervals_,over50_,over100_};
  Start(now,guest_frames);return out;
 }
 private:
 void Start(Clock::time_point now,uint64_t guest){Reset();active_=true;first_=last_=now;first_guest_=last_guest_=guest;}
 bool active_=false;Clock::time_point first_{},last_{};uint64_t first_guest_=0,last_guest_=0;
 std::array<unsigned,41> bins_{};unsigned intervals_=0,over50_=0,over100_=0;double max_ms_=0;
};
}

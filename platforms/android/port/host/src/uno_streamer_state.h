#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace uno::streamer {
using Clock=std::chrono::steady_clock;
enum class Color:uint8_t { kYellow,kRed,kBlue,kGreen };
struct MatchSnapshot {
    unsigned seats{};
    std::optional<unsigned> turn_seat; // native seat, 0-based; serialization is 1-based
    std::optional<Color> color;
    std::array<std::optional<unsigned>,4> scores{};
};
inline constexpr std::string_view kBlank=
    R"({"schema":1,"turnSeat":null,"color":null,"roundScores":[]})";
inline constexpr std::array<std::string_view,4> kColorNames{"yellow","red","blue","green"};
inline std::string Serialize(const MatchSnapshot& s) {
    if(s.seats<2 || s.seats>4) return std::string(kBlank);
    std::string out=R"({"schema":1,"turnSeat":)";
    out+=s.turn_seat && *s.turn_seat<s.seats?std::to_string(*s.turn_seat+1):"null";
    out+=R"(,"color":)";
    if(s.color && static_cast<unsigned>(*s.color)<kColorNames.size()) {
        out+='"';out+=kColorNames[static_cast<unsigned>(*s.color)];out+='"';
    } else out+="null";
    out+=R"(,"roundScores":[)";
    for(unsigned i=0;i<s.seats;++i) {
        if(i) out+=',';
        out+=s.scores[i] && *s.scores[i]<=999999 ? std::to_string(*s.scores[i]) : "null";
    }
    out+="]}";
    return out;
}
class State {
 public:
    void Enable(bool enabled) {
        // The renderer calls this every frame. Same-state calls are
        // linearized at this read and do not contend with the OBS worker.
        if(enabled_.load(std::memory_order_acquire)==enabled) return;
        std::lock_guard lock(mutex_);
        if(enabled_.exchange(enabled,std::memory_order_acq_rel)==enabled) return;
        snapshot_={};
        updated_={};
    }
    bool Enabled() const { return enabled_.load(std::memory_order_acquire); }
    void Publish(const MatchSnapshot& snapshot,Clock::time_point now=Clock::now()) {
        std::lock_guard lock(mutex_);
        if(!Enabled()) return;
        snapshot_=snapshot;
        updated_=now;
    }
    void Clear() {
        std::lock_guard lock(mutex_);
        snapshot_={};updated_={};
    }
    std::string Json(Clock::time_point now=Clock::now()) const {
        std::lock_guard lock(mutex_);
        return !Enabled() || updated_==Clock::time_point{} || now<updated_ ||
          now-updated_>std::chrono::seconds(1)?std::string(kBlank):Serialize(snapshot_);
    }
 private:
    mutable std::mutex mutex_;
    std::atomic<bool> enabled_{};
    MatchSnapshot snapshot_{};
    Clock::time_point updated_{};
};
}

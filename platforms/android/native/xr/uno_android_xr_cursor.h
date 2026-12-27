#pragma once
#include <array>
#include <mutex>
#include <optional>
#include <utility>
namespace uno::xr_android {
// No raw pose/skeleton reaches the game UI; only normalized pointer events.
struct Cursor { float u{},v{}; bool visible{},down{},changed{}; };
class CursorMailbox {
 public:
    void Publish(Cursor e) {
        std::lock_guard lock(m_);
        if(!e.changed) {if(!must_release_)last_=e;return;}
        last_.reset();
        if(length_==queue_.size()){
            // A stalled consumer cannot replay a backlog of hidden clicks.
            length_=0;head_=0;last_.reset();must_release_=true;return;
        }
        if(!must_release_)queue_[((head_+length_++)%queue_.size())]=e;
    }
    void Cancel(){
        std::lock_guard lock(m_);
        length_=0;head_=0;must_release_=true;last_.reset();
    }
    std::optional<Cursor> Next(){
        std::lock_guard lock(m_);
        if(must_release_){must_release_=false;return Cursor{0,0,false,false,true};}
        if(length_){length_--;return queue_[(head_++)%queue_.size()];}
        return std::exchange(last_,std::nullopt);
    }
 private:
    std::mutex m_;
    std::array<Cursor,8> queue_{};
    unsigned head_{},length_{};
    bool must_release_{};
    std::optional<Cursor> last_;
};
}

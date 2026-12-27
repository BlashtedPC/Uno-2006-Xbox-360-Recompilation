#pragma once
#include "uno_streamer_state.h"
#include <memory>

namespace uno::streamer {
inline constexpr unsigned kOverlayPort=19462;
inline constexpr const char* kOverlayURL="http://127.0.0.1:19462/";
class BrowserSource {
 public:
    explicit BrowserSource(State& state);
    ~BrowserSource();
    BrowserSource(const BrowserSource&)=delete;
    BrowserSource& operator=(const BrowserSource&)=delete;
    bool Start();
    // UI-side cancellation must not join a worker serving an HTTP client.
    void RequestStop();
    void Stop();
    bool Listening() const;
 private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}

#pragma once
#include <android/native_window.h>
#include <rex/ui/surface.h>

namespace rex::ui {
class AndroidNativeWindowSurface final : public Surface {
 public:
  // The caller transfers one ANativeWindow reference acquired while keeping
  // SDL's property stable. This keeps the old Vulkan surface alive until
  // the presenter detaches even if Android replaces the Java surface.
  explicit AndroidNativeWindowSurface(ANativeWindow* window) : window_(window) {}
  ~AndroidNativeWindowSurface() override { ANativeWindow_release(window_); }
  TypeIndex GetType() const override { return kTypeIndex_AndroidNativeWindow; }
  ANativeWindow* window() const { return window_; }
 protected:
  bool GetSizeImpl(std::uint32_t& width,std::uint32_t& height) const override {
    const int w=ANativeWindow_getWidth(window_);
    const int h=ANativeWindow_getHeight(window_);
    if (w<=0 || h<=0) return false;
    width=static_cast<std::uint32_t>(w);
    height=static_cast<std::uint32_t>(h);
    return true;
  }
 private:
  ANativeWindow* window_;
};
}


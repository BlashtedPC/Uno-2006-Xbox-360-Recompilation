#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace uno::avatar {
struct Image { unsigned width{}, height{}; std::vector<uint8_t> rgba; };
using DecodePng = std::function<Image(std::span<const uint8_t>)>;
class Model {
 public:
  // Takes owned local-file bytes only. Never accesses the filesystem or network.
  static std::shared_ptr<const Model> Load(std::span<const uint8_t>, const DecodePng&, std::string* error = nullptr);
  size_t ClipCount() const;
  std::string_view ClipName(size_t) const;
  float ClipDuration(size_t) const;
  // Clip -1 selects rest pose. Seconds clamp to clip duration. Straight alpha RGBA.
  Image Render(unsigned size = 128, int clip = -1, float seconds = 0) const;
 private:
  struct Data;
  explicit Model(std::shared_ptr<const Data> data) : data_(std::move(data)) {}
  std::shared_ptr<const Data> data_;
};
}

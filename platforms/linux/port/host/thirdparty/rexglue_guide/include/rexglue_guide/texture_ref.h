#pragma once
#include <imgui.h>
namespace rexglue_guide::ui {
struct TextureRef : ImTextureRef {
  TextureRef() = default;
  TextureRef(ImTextureID id): ImTextureRef(id) {}
  TextureRef(ImTextureRef ref): ImTextureRef(ref) {}
  explicit operator bool() const { return _TexData || _TexID != ImTextureID_Invalid; }
  bool operator==(ImTextureID id) const { return !_TexData && _TexID == id; }
};
}

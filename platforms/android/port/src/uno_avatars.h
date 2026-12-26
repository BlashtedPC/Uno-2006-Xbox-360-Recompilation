#pragma once
#include <cstdint>
#include <filesystem>
#include "uno_avatar_reactions.h"

struct ImDrawList;
namespace rexglue_guide { class Menu; namespace ui { class Textures; } }

namespace uno::avatars {
enum class Mode { kAvatar, kGamerpic, kVideo };
constexpr bool ShowAvatar(Mode mode, bool has_avatar, bool camera_active) {
  return mode == Mode::kAvatar && has_avatar && !camera_active;
}
void SetRoot(const std::filesystem::path& root);
void Stop();
void DrawMenu(rexglue_guide::Menu& menu);
void React(uint64_t scene, Reaction action = Reaction::kPlayCard);
bool DrawPortrait(rexglue_guide::ui::Textures& textures, ImDrawList& draw,
                  float x, float y, float size, Mode mode, bool camera_active, uint64_t scene);
}


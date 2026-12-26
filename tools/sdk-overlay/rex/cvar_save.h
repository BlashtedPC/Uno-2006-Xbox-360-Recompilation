#pragma once

#include <filesystem>
#include <span>
#include <string_view>
#include <utility>

namespace rex::cvar {

// Update selected top-level boolean settings, retaining other TOML values.
bool SaveConfigBooleans(const std::filesystem::path& path,
                        std::span<const std::pair<std::string_view, bool>> values);

}  // namespace rex::cvar

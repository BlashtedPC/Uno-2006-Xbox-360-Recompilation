#pragma once
#include <filesystem>
#include <optional>
namespace uno::sdk015 {
namespace fs = std::filesystem;
struct Layout { fs::path root, config, saves, cache, metadata; };
inline std::optional<Layout> LauncherLayout(fs::path root) {
  if (!root.is_absolute()) return std::nullopt;
  root = root.lexically_normal();
  if (root == root.root_path()) return std::nullopt;
  return Layout{root,root/"uno_2006-v2.toml",root/"userdata",root/"cache-v2",root/"metadata"};
}
}


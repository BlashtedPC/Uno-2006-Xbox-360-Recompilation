#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "uno_custom_music.h"

namespace rex::system::xam {
class ContentManager;
}

namespace rexglue_guide {
class Menu;
}

namespace uno {

class DownloadContent {
 public:
  void Install(std::filesystem::path root, const std::filesystem::path& cache,
               rex::system::xam::ContentManager& content, const std::filesystem::path& userdata);
  void Shutdown() { music_.Shutdown(); }

 private:
  struct Pack {
    std::string filename;
    std::string display_name;
    bool candidate = false;
    std::string status = "Not loaded";
  };

  void Scan();
  void Draw(rexglue_guide::Menu& menu);

  std::filesystem::path root_;
  std::vector<Pack> packs_;
  std::string scan_error_;
  std::string load_error_;
  CustomMusic music_;
};

}  // namespace uno

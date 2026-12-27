#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "uno_custom_music.h"

namespace rex::xam {
class IContentManager;
}

namespace rexglue_guide {
class Menu;
}

namespace uno {

class DownloadContent {
 public:
  void Install(std::filesystem::path root, const std::filesystem::path& cache,
               rex::xam::IContentManager& content, const std::filesystem::path& userdata);
  void Shutdown() { music_.Shutdown(); }

 private:
  struct Pack {
    std::string filename;
    std::string display_name;
    bool candidate = false;
    std::string status = "Not loaded";
    std::filesystem::path source;
    std::string kind = "Unrecognized content";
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

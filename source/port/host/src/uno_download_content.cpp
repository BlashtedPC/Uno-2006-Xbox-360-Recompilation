#include "uno_download_content.h"
#include "uno_dlc_paths.h"
#include "../thirdparty/rexglue_guide/src/uno_online_version.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>
#include <regex>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <SDL3/SDL_misc.h>
#ifdef _WIN32
#include <windows.h>
#include <SDL3/SDL_events.h>
#endif


#include <rex/hash.h>
#include <rex/ppc/hook.h>
#include <rex/string/text.h>
#include <rex/xam/content_manager.h>
#include <rexglue_guide/guide.h>

#include "uno_deck_payload.h"
#include "uno_stfs.h"
#include "../thirdparty/rexglue_guide/src/live_sessions.h"

namespace uno {
namespace {

namespace fs = std::filesystem;

constexpr std::string_view kMenuId = "uno_download_content";
constexpr std::string_view kOnlineDeckErrorMenu = "uno_online_deck_error";
constexpr uint32_t kUnoTitle = 0x584107F3;
constexpr auto& kDeckFiles = deck_payload::kCore;

#ifdef _WIN32
std::wstring EnvironmentText(const wchar_t* name) {
  std::wstring value(32768, L'\0');
  const auto size = GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(value.size()));
  if (!size || size >= value.size()) return {};
  value.resize(size);
  return value;
}
bool CanUpdateAndRestart() { return !EnvironmentText(L"UNO_UPDATE_TOOL").empty(); }
void UpdateAndRestart() {
  const auto tool = EnvironmentText(L"UNO_UPDATE_TOOL");
  std::wstring command = L"\"" + tool + L"\" --update-restart \"--out=" + EnvironmentText(L"UNO_UPDATE_PREPARED") +
                         L"\" \"--standalone-update-root=" + EnvironmentText(L"UNO_UPDATE_ROOT") +
                         L"\" --wait-pid=" + std::to_wstring(GetCurrentProcessId());
  STARTUPINFOW startup{sizeof(startup)};
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(tool.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE,
                      nullptr, nullptr, &startup, &process)) return;
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  SDL_Event quit{};
  quit.type = SDL_EVENT_QUIT;
  SDL_PushEvent(&quit);
}
#else
bool CanUpdateAndRestart() { return false; }
void UpdateAndRestart() {}
#endif

bool IsDeckDirectory(const fs::path& path) {
  std::error_code ec;
  if (!fs::is_directory(fs::symlink_status(path, ec))) return false;
  for (const auto file : kDeckFiles) {
    if (!fs::is_regular_file(fs::symlink_status(path / file, ec))) {
      return false;
    }
  }
  return true;
}

std::string FoldPath(std::string name) {
  for (char& ch : name) {
    if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
  }
  return name;
}

void CheckDeckEntries(const std::vector<uno_stfs::Entry>& entries, size_t package_size) {
  std::unordered_set<std::string> paths;
  uint64_t total_size = 0;
  for (const auto& entry : entries) {
    const std::string name = FoldPath(entry.name);
    std::string_view stem(name.data(), std::min(name.find('.'), name.size()));
    const auto last = stem.find_last_not_of(' ');
    if (last != std::string_view::npos) stem = stem.substr(0, last + 1);
    const bool device = stem == "con" || stem == "prn" || stem == "aux" || stem == "nul" ||
                        stem == "conin$" || stem == "conout$" ||
                        (stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) &&
                         stem.back() >= '0' && stem.back() <= '9');
    if (name.empty() || device || name.front() == ' ' || name.back() == '.' || name.back() == ' ' ||
        name.find_first_of("<>\"|?*") != std::string::npos ||
        std::ranges::any_of(name, [](unsigned char ch) { return ch < 32 || ch > 126; }) ||
        !paths.insert(FoldPath(entry.path.generic_string())).second) {
      throw std::runtime_error("Deck archive contains an invalid or duplicate entry path.");
    }
    if (!entry.directory) total_size += entry.size;
    if (total_size > package_size) throw std::runtime_error("Deck archive exceeds its data size.");
  }
  for (const auto file : kDeckFiles) {
    if (!std::ranges::any_of(entries, [file](const uno_stfs::Entry& entry) {
          return !entry.directory && entry.parent == 0xFFFF &&
                 FoldPath(entry.name) == FoldPath(std::string(file));
        })) {
      throw std::runtime_error("Deck archive is missing a required UnoTheme file.");
    }
  }
}

fs::path PrepareDeck(const fs::path& source, const fs::path& cache_root) {
  if (IsDeckDirectory(source)) return source;

  uno_stfs::StfsReader archive(source);
  if (!archive.IsMarketplacePackage(kUnoTitle)) {
    throw std::runtime_error("Expected a UNO deck archive.");
  }
  const auto bytes = archive.PackageBytes();
  const auto entries = archive.ListEntries();
  CheckDeckEntries(entries, bytes.size());

  const auto cache = cache_root / "uno-marketplace-v1";
  fs::create_directories(cache);
  const auto parent = fs::canonical(cache);
  const auto key = rex::HashBytes(bytes);
  const auto destination = parent / key;
  if (IsDeckDirectory(destination)) return destination;

  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto staging = parent / (key + ".staging-" + std::to_string(stamp));
  if (!fs::create_directory(staging)) throw std::runtime_error("Could not stage the deck archive.");
  const auto cleanup = [&] {
    std::error_code ec;
    if (fs::canonical(staging, ec) == staging && !ec) fs::remove_all(staging, ec);
  };
  try {
    archive.Extract(entries, staging);
    if (!IsDeckDirectory(staging)) throw std::runtime_error("The extracted deck is incomplete.");
    std::error_code ec;
    fs::rename(staging, destination, ec);
    if (ec) {
      if (!IsDeckDirectory(destination)) throw std::system_error(ec);
      cleanup();
    }
  } catch (...) {
    cleanup();
    throw;
  }
  return destination;
}

// UNO advertises the title ID and ThemeInfo's OfferID as a single 64-bit value.
struct DeckIdentity { uint64_t id; std::string fingerprint; std::string swf; };
std::optional<DeckIdentity> ReadDeckIdentity(const fs::path& directory) {
  std::ifstream xml(directory / "UnoTheme.xml", std::ios::binary);
  std::string prefix(65536, '\0');
  xml.read(prefix.data(), static_cast<std::streamsize>(prefix.size()));
  prefix.resize(static_cast<size_t>(xml.gcount()));
  const bool big_endian = prefix.starts_with("\xFE\xFF");
  if (big_endian || prefix.starts_with("\xFF\xFE")) {
    std::u16string decoded;
    for (size_t i = 2; i + 1 < prefix.size(); i += 2) {
      const auto high = static_cast<unsigned char>(prefix[i + (big_endian ? 0 : 1)]);
      const auto low = static_cast<unsigned char>(prefix[i + (big_endian ? 1 : 0)]);
      decoded.push_back(static_cast<char16_t>((high << 8) | low));
    }
    prefix = rex::string::ToUTF8(decoded);
  }
  static const std::regex offer(R"xml(<ThemeInfo\s+[^>]*\bOfferID\s*=\s*["']([0-9A-Fa-f]{1,8})["'])xml");
  std::smatch match;
  if (!std::regex_search(prefix, match, offer)) return {};
  const std::string id = match[1].str();
  // Look only at the opening ThemeInfo tag containing the validated OfferID.
  const size_t start = static_cast<size_t>(match.position());
  const size_t end = prefix.find('>', start);
  if (end == std::string::npos) return {};
  const std::string tag = prefix.substr(start, end - start + 1);
  static const std::regex swf_attr(R"xml(\sSwf\s*=\s*["']([^"'<>]+)["'])xml");
  if (!std::regex_search(tag, match, swf_attr) ||
      !deck_payload::ValidSwfName(match[1].str())) return {};
  const std::string swf = match[1].str();
  uint32_t offer_id = 0;
  const auto parsed = std::from_chars(id.data(), id.data() + id.size(), offer_id, 16);
  if (parsed.ec != std::errc{} || !offer_id) return {};

  std::string hashes;
  for (const auto file : kDeckFiles) {
    const auto hash = rex::HashFile(directory / file);
    if (hash.empty()) return {};
    hashes += hash;
  }
  const auto deck_id = (uint64_t{kUnoTitle} << 32) | offer_id;
  return DeckIdentity{deck_id, rex::HashBytes(hashes), swf};
}

constexpr std::string_view kManagedMarker = ".uno-recomp-official";
constexpr std::string_view kManagedPrefix = "UNO-AutoDeck-";

// The SDK enumerates marketplace packages from the shared (account zero) title folder.
std::string PackageName(uint64_t id) { return std::string(kManagedPrefix) + std::to_string(uint32_t(id)); }

void RemoveManagedDeck(const fs::path& package) {
  std::error_code ec;
  const auto expected = package.lexically_normal();
  if (fs::weakly_canonical(package, ec) != expected || ec ||
      !fs::is_regular_file(fs::symlink_status(package / kManagedMarker, ec))) return;
  // Older managed directories have marker version 1 and no staged SWF/audio.
  // Version 2 records exactly the safe SWF basename that we wrote.
  std::string version, swf;
  std::ifstream marker(package / kManagedMarker);
  if (std::getline(marker, version) && version == "2" && std::getline(marker, swf) &&
      deck_payload::ValidSwfName(swf)) {
    fs::remove(package / swf, ec);
    for (const auto audio : deck_payload::kAudio) fs::remove(package / audio, ec);
  }
  marker.close();
  for (const auto filename : kDeckFiles) fs::remove(package / filename, ec);
  fs::remove(package / kManagedMarker, ec);
  fs::remove(package, ec);  // Do not remove an unexpected directory tree.
}

void StageDeck(const fs::path& package, const fs::path& source,
                       const DeckIdentity& deck, std::string_view title,
                       rex::xam::IContentManager& content) {
  const auto payload = deck_payload::FilesToStage(source, deck.swf);
  if (!fs::create_directory(package)) throw std::runtime_error("Deck destination already exists.");
  try {
    std::ofstream marker(package / kManagedMarker);
    marker << "2\n" << deck.swf << "\n";
    marker.close();
    if (!marker) throw std::runtime_error("Could not mark the installed deck.");
    for (const auto& [input, name] : payload) fs::copy_file(input, package / name);
    rex::kernel::XCONTENT_AGGREGATE_DATA data{};
    data.device_id = 1;
    data.xuid = 0;
    data.title_id = kUnoTitle;
    data.content_type = rex::kernel::XContentType::kMarketplaceContent;
    data.SetFileName(PackageName(deck.id));
    data.SetDisplayName(rex::string::PathToUTF16(rex::string::to_path(title)));
    if (!content.WriteContentHeaderFile(0, data, 1)) {
      throw std::runtime_error("Could not write the deck metadata.");
    }
  } catch (...) {
    RemoveManagedDeck(package);
    throw;
  }
}

}  // namespace

void DownloadContent::Install(std::filesystem::path root, const std::filesystem::path& cache,
                              rex::xam::IContentManager& content, const fs::path& userdata) {
  root_ = std::move(root);
  Scan();
  music_.Install(root_.parent_path() / "Music");

  std::error_code ec;
  const auto base = fs::weakly_canonical(userdata, ec);
  const auto content_root = base / "0000000000000000" / "584107F3" / "00000002";
  if (!ec) fs::create_directories(content_root, ec);
  if (ec) {
    load_error_ = "Unable to initialize the local deck cache: " + ec.message();
  } else {
    const fs::directory_iterator end;
    for (fs::directory_iterator entry(content_root, ec); !ec && entry != end; entry.increment(ec)) {
      const auto name = rex::string::PathToUTF8(entry->path().filename());
      if (name.starts_with(kManagedPrefix)) {
        const auto suffix = std::string_view(name).substr(kManagedPrefix.size());
        uint32_t id = 0;
        const auto parsed = std::from_chars(suffix.data(), suffix.data() + suffix.size(), id);
        if (id && parsed.ec == std::errc{} && parsed.ptr == suffix.data() + suffix.size()) {
          RemoveManagedDeck(entry->path());
        }
      }
    }
    struct Prepared { Pack* pack; DeckIdentity deck; fs::path source; std::string_view official_name; };
    std::vector<Prepared> ready;
    for (auto& pack : packs_) {
      if (!pack.candidate) continue;
      try {
        const auto directory = PrepareDeck(pack.source, cache);
        const auto identity = ReadDeckIdentity(directory);
        if (!identity) throw std::runtime_error("The deck has no valid theme offer ID or SWF filename.");
        const auto name = rexglue_guide::sessions::OfficialUnoDeckName(identity->id, identity->fingerprint);
        pack.kind = name.empty() ? "Unofficial deck mod" : "Official DLC deck";
        ready.push_back({&pack, *identity, directory, name});
      } catch (const std::exception& error) {
        pack.status = error.what();
      }
    }
    // Official pack takes a duplicate offer ID; otherwise DLC/Mods wins, then filename order.
    std::ranges::stable_sort(ready, {}, [](const Prepared& p) { return p.official_name.empty(); });
    std::unordered_set<uint64_t> mounted;
    for (const auto& item : ready) {
      auto& pack = *item.pack;
      if (mounted.contains(item.deck.id)) {
        pack.status = "Not loaded: another installed pack uses the same deck ID.";
        continue;
      }
      try {
        if (!item.official_name.empty()) pack.display_name = item.official_name;
        StageDeck(content_root / PackageName(item.deck.id), item.source, item.deck, pack.display_name, content);
        mounted.insert(item.deck.id);
        pack.status = "Supported";
        rexglue_guide::sessions::SetUnoMountedDeck(item.deck.id, item.deck.fingerprint);
      } catch (const std::exception& error) {
        pack.status = error.what();
      }
    }
  }

  using namespace rexglue_guide::sessions::uno_online_version;
  for (const auto need_update : {true, false}) {
    const auto id = need_update ? kUpdateMenu : kUnavailableMenu;
    rexglue_guide::AddMenu({
        .id = std::string(id),
        .title = need_update ? "UNO Update Required" : "Couldn't Check for Updates",
        .place = rexglue_guide::MenuPlace::kDetached,
        .window = {.anchor = rexglue_guide::MenuAnchor::kCenter, .hold_input = true},
        .build = [need_update, id](rexglue_guide::Menu& menu) {
          menu.Text(need_update ? kUpdateText :
              std::string_view("Couldn't check for UNO updates. Try online again shortly. Offline play is still available."));
          if (need_update) {
            if (CanUpdateAndRestart()) { if (menu.Button("Update and Restart")) UpdateAndRestart(); }
            else if (menu.Button("Get the Update")) SDL_OpenURL(
                "https://github.com/BlashtedPC/Uno-2006-Xbox-360-Recompilation/releases/latest");
          }
          if (menu.Button("OK")) rexglue_guide::ShowMenu(id, false);
        },
    });
  }
  rexglue_guide::AddMenu({
      .id = std::string(kOnlineDeckErrorMenu),
      .title = "Online Deck Unavailable",
      .place = rexglue_guide::MenuPlace::kDetached,
      .window = {.anchor = rexglue_guide::MenuAnchor::kCenter, .hold_input = true},
      .build = [](rexglue_guide::Menu& menu) {
        menu.Text("This lobby's deck is unavailable. For unofficial decks, install the exact same deck in DLC and restart UNO.");
        if (menu.Button("OK")) rexglue_guide::ShowMenu(kOnlineDeckErrorMenu, false);
      },
  });
  rexglue_guide::AddMenu({
      .id = std::string(kMenuId),
      .title = "Download Content",
      .place = rexglue_guide::MenuPlace::kDetached,
      .window = {.height = 420.0f, .hold_input = true},
      .build = [this](rexglue_guide::Menu& menu) { Draw(menu); },
  });
  rexglue_guide::AddMenu({
      .id = "uno_guide_download_content",
      .title = "Download Content",
      .place = rexglue_guide::MenuPlace::kGamesRow,
      .build = [this](rexglue_guide::Menu& menu) { Draw(menu); },
  });
  rexglue_guide::AddMenu({
      .id = "uno_custom_music",
      .title = "Custom Music",
      .place = rexglue_guide::MenuPlace::kSettingsRow,
      .build = [this](rexglue_guide::Menu& menu) { music_.Draw(menu); },
  });
}

void DownloadContent::Scan() {
  packs_.clear();
  scan_error_.clear();
  const auto folders=dlc_paths::For(root_);
  const auto& preferred=folders.preferred;
  std::error_code create_error;
  fs::create_directories(preferred, create_error);
  if (create_error) scan_error_ = "Unable to initialize DLC/Mods. " + create_error.message();

  // Preferred platform folder first, other platform spelling second, then
  // original direct DLC children. Preserve legacy files in place and never
  // treat the Mods container itself as a deck.
  const auto scan = [&](const fs::path& dir, bool legacy) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return;
    std::vector<Pack> found;
    const fs::directory_iterator end;
    for (fs::directory_iterator it(dir, ec); !ec && it != end; it.increment(ec)) {
      std::error_code entry_error;
      const auto status = it->symlink_status(entry_error);
      if (entry_error || fs::is_symlink(status)) continue;
      const auto filename = rex::string::PathToUTF8(it->path().filename());
      if ((legacy && fs::is_directory(status) && dlc_paths::SkipLegacyContainer(it->path(),folders)) ||
          filename == "dlc-selection.txt" || filename.starts_with("dlc-selection.txt.")) continue;
      if (IsDeckDirectory(it->path())) {
        found.push_back({filename, filename, true, "Not loaded", it->path()});
      } else if (fs::is_regular_file(status)) {
        const auto metadata = uno_stfs::StfsReader::MarketplaceDisplayName(it->path(), kUnoTitle);
        if (!metadata) {
          found.push_back({filename, filename, false, "Unsupported file", it->path()});
          continue;
        }
        std::string title(rex::string::Trim(rex::string::ToUTF8(*metadata)));
        if (title == "35th Anniversary Deck") title = "35th Anniversary Deck Pack";
        found.push_back({filename, title.empty() ? filename : std::move(title), true, "Not loaded", it->path()});
      } else if (fs::is_directory(status)) {
        found.push_back({filename, filename, false, "Unsupported folder", it->path()});
      }
    }
    std::ranges::sort(found, {}, &Pack::filename);
    for (auto& item : found) packs_.push_back(std::move(item));
    if (ec && scan_error_.empty()) scan_error_ = "Unable to read the DLC/Mods folders. " + ec.message();
  };
  for(const auto& folder:dlc_paths::Existing(folders))scan(folder.path,folder.legacy);
}

void DownloadContent::Draw(rexglue_guide::Menu& menu) {
  using Tone = rexglue_guide::Menu::Tone;
  if (packs_.empty()) menu.Text("No DLC or mods found.", Tone::kDim);
  for (const auto& pack : packs_) {
    menu.Text(pack.display_name + " (" + (pack.status == "Supported" ? "Installed / compatible" : pack.status) + ")", pack.status == "Supported" ? Tone::kDim : Tone::kError);
    menu.Text(pack.kind, Tone::kDim);
  }
  if (!scan_error_.empty()) menu.Text(scan_error_, Tone::kError);
  if (!load_error_.empty()) menu.Text(load_error_, Tone::kError);
  menu.Text("Add a UNO Xbox 360 deck archive or an unpacked deck folder to DLC/Mods. Older files in the other DLC folder layout still work.");
  menu.Text("DLC/Mods Folder: " + rex::string::PathToUTF8(dlc_paths::For(root_).preferred), Tone::kDim);
  menu.Text("Decks in this folder load automatically. Restart UNO after adding or removing a deck.");
}

}  // namespace uno

REX_HOOK_RAW(sub_920A2910) {
  // The main menu stores its Download Content button at scene offset 96.
  if (ctx.r3.u32 && ctx.r4.u32 && ctx.r6.u32 &&
      ctx.r4.u32 == REX_LOAD_U32(ctx.r3.u32 + 96)) {
    rexglue_guide::ShowMenu(uno::kMenuId);
    REX_STORE_U32(ctx.r6.u32, 1);
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_920A2910(ctx, base);
}

REX_HOOK_RAW(sub_920A6B50) {
  // Theme Decks has its own shortcut to the same Download Content menu.
  if (ctx.r3.u32 && ctx.r4.u32 && ctx.r6.u32 &&
      ctx.r4.u32 == REX_LOAD_U32(ctx.r3.u32 + 80)) {
    rexglue_guide::ShowMenu(uno::kMenuId);
    REX_STORE_U32(ctx.r6.u32, 1);
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_920A6B50(ctx, base);
}

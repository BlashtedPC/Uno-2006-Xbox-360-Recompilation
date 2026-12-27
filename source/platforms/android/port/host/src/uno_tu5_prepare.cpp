#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <optional>

#include <windows.h>
#include <vector>

#include "uno_stfs.h"
#include "uno_update_check.h"
#include "uno_vr_startup.h"

namespace fs = std::filesystem;

namespace {

std::wstring Argument(int argc, wchar_t** argv, const std::wstring& name) {
  const std::wstring prefix = L"--" + name + L"=";
  for (int i = 1; i < argc; ++i) {
    const std::wstring_view value(argv[i]);
    if (value.rfind(prefix, 0) == 0) return std::wstring(value.substr(prefix.size()));
  }
  return {};
}

std::wstring Quote(std::wstring_view value) {
  std::wstring result(1, L'"');
  size_t backslashes = 0;
  for (const wchar_t ch : value) {
    if (ch == L'\\') {
      ++backslashes;
      continue;
    }
    result.append(ch == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
    backslashes = 0;
    result.push_back(ch);
  }
  result.append(backslashes * 2, L'\\');
  result.push_back(L'"');
  return result;
}

int Run(const fs::path& program, const std::vector<std::wstring>& args,
        const fs::path& directory, bool wait, DWORD creation_flags = 0) {
  auto command = Quote(program.native());
  for (const auto& arg : args) {
    command.push_back(L' ');
    command += Quote(arg);
  }
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE, creation_flags, nullptr,
                      directory.c_str(), &startup, &process)) {
    throw std::runtime_error("Could not start the local build or game (Windows error " +
                             std::to_string(GetLastError()) + ").");
  }
  CloseHandle(process.hThread);
  DWORD code = 0;
  if (wait && (WaitForSingleObject(process.hProcess, INFINITE) != WAIT_OBJECT_0 ||
               !GetExitCodeProcess(process.hProcess, &code))) code = 1;
  CloseHandle(process.hProcess);
  return static_cast<int>(code);
}

fs::path ToolFolder() {
  std::wstring path(32768, L'\0');
  const auto size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
  if (!size || size == path.size()) throw std::runtime_error("Could not locate the setup tools.");
  path.resize(size);
  return fs::path(path).parent_path();
}

bool Ready(const fs::path& path) {
  std::error_code ec;
  for (const auto* file : {"install-ready.txt", "bin/uno_2006.exe", "bin/rexruntime.dll",
                           "bin/rexgpu-xenos.dll", "game/default.xex", "game/default.xexp",
                           "update/Uno.xzp"}) {
    if (!fs::is_regular_file(path / file, ec)) return false;
  }
  return true;
}
bool CopyFolder(const fs::path& source, const fs::path& destination,
                std::string& error) {
  std::error_code ec;
  for (fs::recursive_directory_iterator it(source, ec), end;
       !ec && it != end; it.increment(ec)) {
    const auto status = it->symlink_status(ec);
    if (ec) break;
    const auto relative = fs::relative(it->path(), source, ec);
    if (ec) break;
    const auto target = destination / relative;
    if (fs::is_symlink(status)) {
      error = "Symbolic links are not accepted: " + it->path().string();
      return false;
    }
    if (fs::is_directory(status)) {
      fs::create_directories(target, ec);
    } else if (fs::is_regular_file(status)) {
      fs::create_directories(target.parent_path(), ec);
      if (!ec) fs::copy_file(it->path(), target, fs::copy_options::none, ec);
    } else {
      error = "Unsupported game file: " + it->path().string();
      return false;
    }
    if (ec) break;
  }
  if (ec) {
    error = "Could not copy game files: " + ec.message();
    return false;
  }
  return true;
}

bool ExtractOrCopy(const fs::path& input, const fs::path& output,
                   std::string& error, bool title_update = false) {
  std::error_code ec;
  if (fs::is_directory(input, ec) && !ec) return CopyFolder(input, output, error);
  if (!fs::is_regular_file(input, ec) || ec) {
    error = "Input is not a game folder or STFS package: " + input.string();
    return false;
  }
  try {
    uno_stfs::StfsReader reader(input);
    if (title_update && !reader.IsTitleUpdatePackage(0x584107F3)) {
      error = "Select the UNO Title Update 5 STFS package for the update input.";
      return false;
    }
    const auto entries = reader.ListEntries();
    reader.Extract(entries, output);
  } catch (const std::exception& e) {
    error = "Could not extract " + input.filename().string() + ": " + e.what();
    return false;
  }
  return true;
}

bool RequireFile(const fs::path& root, const char* name, std::string& error) {
  std::error_code ec;
  if (!fs::is_regular_file(root / name, ec) || ec) {
    error = "Required file is missing: " + (root / name).string();
    return false;
  }
  return true;
}

bool IsSupportedTitleUpdate(const fs::path& patch) {
  constexpr uint32_t kPatchDescriptor = 0x000005FF;
  constexpr uint32_t kTitleUpdate5Version = 0x00000601;
  const auto read_be = [](const unsigned char* data) {
    return (uint32_t(data[0]) << 24) | (uint32_t(data[1]) << 16) |
           (uint32_t(data[2]) << 8) | uint32_t(data[3]);
  };
  std::ifstream input(patch, std::ios::binary);
  std::array<unsigned char, 24> header{};
  if (!input.read(reinterpret_cast<char*>(header.data()), header.size()) ||
      read_be(header.data()) != 0x58455832) return false;  // XEX2
  const auto count = read_be(header.data() + 20);
  if (count > 256) return false;
  std::array<unsigned char, 8> entry{};
  for (uint32_t i = 0; i < count; ++i) {
    if (!input.read(reinterpret_cast<char*>(entry.data()), entry.size())) return false;
    if (read_be(entry.data()) != kPatchDescriptor) continue;
    input.seekg(read_be(entry.data() + 4));
    return input.read(reinterpret_cast<char*>(entry.data()), entry.size()) &&
           read_be(entry.data()) >= 0x4C &&
           read_be(entry.data() + 4) == kTitleUpdate5Version;
  }
  return false;
}

bool CreateMenuAliases(const fs::path& root, std::string& error) {
  std::error_code ec;
  const auto splash = root / "Uno_Splash_Xenon.swf";
  const auto localized_splash = root / "en_Uno_Splash_Xenon.swf";
  if (!fs::is_regular_file(splash, ec) || ec) {
    error = "The original UNO splash asset is missing.";
    return false;
  }
  fs::copy_file(splash, localized_splash, fs::copy_options::none, ec);
  if (ec && ec != std::errc::file_exists) {
    error = "Could not create the localized UNO splash asset: " + ec.message();
    return false;
  }
  ec.clear();
  for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
    if (!it->is_regular_file()) continue;
    const auto filename = it->path().filename().string();
    std::string lower = filename;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower.rfind("menu", 0) != 0 || it->path().extension() != ".swf") continue;
    const auto alias = root / ("en_" + filename);
    ec.clear();
    fs::copy_file(it->path(), alias, fs::copy_options::none, ec);
    if (ec && ec != std::errc::file_exists) {
      error = "Could not create localized menu alias for " + filename + ": " + ec.message();
      return false;
    }
  }
  if (ec) {
    error = "Could not enumerate menu assets: " + ec.message();
    return false;
  }
  return true;
}

}  // namespace

namespace {

std::optional<fs::path> NewerPreparedRelease(const fs::path& root) {
  std::error_code ec;
  auto best = uno_update::kCurrent;
  std::optional<fs::path> result;
  for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
    const auto tag = it->path().filename().string();
    const auto version = uno_update::ParseVersion(tag);
    if (!version || *version <= best || !it->is_directory(ec) || ec) continue;
    const auto path = it->path();
    if (!fs::is_regular_file(path / "update-ready.txt", ec) || ec ||
        !fs::is_regular_file(path / "tools/uno_2006_prepare.exe", ec) || ec ||
        !Ready(path / "prepared")) {
      ec.clear();
      continue;
    }
    best = *version;
    result = path;
  }
  return result;
}

void StartOptInVr(const fs::path& prepared, bool launcher_play) {
  const auto read_env = [](const wchar_t* name) -> fs::path {
    std::wstring value(32768, L'\0');
    const auto chars = GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(value.size()));
    if (!chars || chars >= value.size()) return {};
    value.resize(chars);
    const fs::path path(value);
    return path.is_absolute() ? path : fs::path{};
  };
  const auto configured = launcher_play ? read_env(L"RECOMPLAUNCHER_DATA") :
                                           read_env(L"UNO_STANDALONE_CONFIG");
  if (configured.empty()) return;
  const auto settings = launcher_play ? configured / "uno_2006.toml" : configured;
  std::error_code ec;
  const auto size = fs::file_size(settings, ec);
  if (ec || !size || size > 1024*1024) return;
  std::ifstream file(settings, std::ios::binary);
  if (!file) return;
  const auto vr = uno::vr::ReadOptions(file);
  if (!vr.enabled) return;
  const auto home = ToolFolder();
  const auto script = home / "Start UNO VR.ps1";
  if (!fs::is_regular_file(script) || !fs::is_regular_file(home / "vr/UnoVrScreen.exe")) return;
  std::wstring system(32768, L'\0');
  const auto system_size = GetSystemDirectoryW(system.data(), static_cast<UINT>(system.size()));
  if (!system_size || system_size >= system.size()) return;
  system.resize(system_size);
  const auto ps = fs::path(system) / "WindowsPowerShell/v1.0/powershell.exe";
  SetEnvironmentVariableW(L"UNO_VR_ENABLED", L"true");
  SetEnvironmentVariableW(L"UNO_VR_INPUT_MODE", vr.mode.c_str());
  SetEnvironmentVariableW(L"UNO_VR_GAZE_DWELL_MS", std::to_wstring(vr.dwell).c_str());
  // Spawn a bundled helper without blocking the game or changing its focus.
  Run(ps, {L"-NoProfile", L"-NonInteractive", L"-ExecutionPolicy", L"Bypass", L"-File",
           script.native(), L"-Automatic", L"-PreparedRoot", prepared.native()},
      home, false, CREATE_NO_WINDOW);
}

void StartStandaloneUpdate(const fs::path& root, const fs::path& prepared) {
  const auto home = ToolFolder();
  const auto script = home / "tools/standalone-update.ps1";
  if (!fs::is_regular_file(script)) return;
  std::wstring system(32768, L'\0');
  const auto size = GetSystemDirectoryW(system.data(), static_cast<UINT>(system.size()));
  if (!size || size >= system.size()) return;
  system.resize(size);
  const auto ps = fs::path(system) / "WindowsPowerShell/v1.0/powershell.exe";
  const std::wstring version(uno_update::kVersion.begin(), uno_update::kVersion.end());
  Run(ps, {L"-NoProfile", L"-NonInteractive", L"-ExecutionPolicy", L"Bypass",
           L"-File", script.native(), L"-Root", root.native(), L"-Prepared", prepared.native(),
           L"-CurrentVersion", version}, home, false, CREATE_NO_WINDOW);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  const fs::path game_input = Argument(argc, argv, L"game");
  fs::path content_input = Argument(argc, argv, L"content");
  if (content_input.empty()) content_input = Argument(argc, argv, L"tu5");
  const fs::path output = Argument(argc, argv, L"out");
  const std::wstring_view first = argc > 1 ? argv[1] : L"";
  const bool play = first == L"--play";
  const auto has_flag = [&](std::wstring_view flag) {
    return std::find_if(argv + 1, argv + argc, [&](const wchar_t* arg) {
      return std::wstring_view(arg) == flag;
    }) != argv + argc;
  };
  const bool launcher_play = has_flag(L"--launcher-play") || uno_update::UnderRecompLauncher();
  if (first == L"--check-update") {
    if (!launcher_play) uno_update::Check({}, true);
    return 0;
  }
  const bool accept_vs_license = std::find_if(argv + 1, argv + argc, [](const wchar_t* arg) {
    return std::wstring_view(arg) == L"--accept-vs-license";
  }) != argv + argc;
  const bool launcher_setup = std::find_if(argv + 1, argv + argc, [](const wchar_t* arg) {
    return std::wstring_view(arg) == L"--recomplauncher-setup";
  }) != argv + argc;
  if (play && !output.empty()) {
    try {
      const auto path = fs::absolute(output).lexically_normal();
      if (!Ready(path)) throw std::runtime_error("Run UNO Easy Setup to build the game first.");
      // The Guide uses the same editor and manifest as the extracted setup tools.
      SetEnvironmentVariableW(L"UNO_SETTINGS_TOOL_ROOT", ToolFolder().c_str());
      if (!launcher_play) {
        // Inherited by a staged preparer as well as the game it launches.
        std::wstring local(32768, L'\0');
        const auto size = GetEnvironmentVariableW(L"LOCALAPPDATA", local.data(),
                                                   static_cast<DWORD>(local.size()));
        if (size && size < local.size()) {
          local.resize(size);
          const auto profile = fs::path(local) / L"UNO-Recomp-Settings/uno_2006.toml";
          if (profile.is_absolute())
            SetEnvironmentVariableW(L"UNO_STANDALONE_CONFIG", profile.c_str());
        }
      } else {
        SetEnvironmentVariableW(L"UNO_STANDALONE_CONFIG", nullptr);
      }
      const std::vector<std::wstring> arguments{
          L"--game_data_root=" + (path / "game").native(),
          L"--update_data_root=" + (path / "update").native()};
      if (!launcher_play && !has_flag(L"--no-update-check")) {
        const fs::path forwarded_root = Argument(argc, argv, L"standalone-update-root");
        const auto updates = forwarded_root.empty() ? path / ".standalone-updates" : forwarded_root;
        std::optional<fs::path> newer;
        try {
          newer = NewerPreparedRelease(updates);
        } catch (...) {
          // An unreadable update folder must not stop the existing game.
        }
        std::error_code same_exe_error;
        if (newer && !fs::equivalent(*newer / "tools/uno_2006_prepare.exe",
                                     ToolFolder() / "uno_2006_prepare.exe", same_exe_error)) {
          const auto exe = *newer / "tools/uno_2006_prepare.exe";
          try {
            return Run(exe, {L"--play", L"--out=" + (*newer / "prepared").native(),
                             L"--standalone-update-root=" + updates.native()},
                       exe.parent_path(), true);
          } catch (const std::exception&) {
            // If the staged launcher itself cannot start, retain this copy.
          }
        }
        try {
          StartStandaloneUpdate(updates, path);
        } catch (...) {
          // Updater errors never block play.
        }
      }
      // Opt-in VR follows the final prepared install, including a staged update.
      try { StartOptInVr(path, launcher_play); } catch (...) {}
      return Run(path / "bin" / "uno_2006.exe", arguments, path / "bin", true);
    } catch (const std::exception& e) {
      std::cerr << e.what() << '\n';
      return 2;
    }
  }
  if (game_input.empty() || content_input.empty() || output.empty()) {
    std::cerr << "Usage: uno_2006_prepare.exe --game=PATH --content=PATH --out=PATH "
                 "[--accept-vs-license]\n";
    return 2;
  }

  if (launcher_setup && !accept_vs_license) {
    std::cerr << "Select Install missing Microsoft Visual Studio Build Tools in Easy Setup to continue.\n";
    return 2;
  }

  std::error_code ec;
  const auto game_source = fs::absolute(game_input).lexically_normal();
  const auto content_source = fs::absolute(content_input).lexically_normal();
  const auto destination = fs::absolute(output).lexically_normal();
  if (fs::exists(destination, ec) || ec) {
    if (!ec && Ready(destination)) {
      std::cout << "progress 1 UNO is already built on this PC\n";
      return 0;
    }
    std::cerr << "Refusing to replace existing install: " << destination.string() << "\n";
    return 3;
  }

  const auto parent = destination.parent_path();
  // The launcher action can open the folder as soon as Easy Setup finishes,
  // even before the first launch. Standalone creates its own DLC sibling.
  if (launcher_play || launcher_setup) {
    std::error_code optional;
    fs::create_directories(parent / "Avatars", optional);
  }
  fs::create_directories(parent, ec);
  if (ec) {
    std::cerr << "Could not create install parent: " << ec.message() << "\n";
    return 4;
  }
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto staging = parent / (destination.filename().string() + ".staging-" +
                                 std::to_string(stamp));
  if (!fs::create_directory(staging, ec) || ec) {
    std::cerr << "Could not create unique staging directory: " << ec.message() << "\n";
    return 5;
  }

  const auto game_root = staging / "game";
  const auto update_root = staging / "update";
  std::string error;
  try {
    fs::create_directories(game_root);
    fs::create_directories(update_root);
    if (!ExtractOrCopy(game_source, game_root, error) ||
        !ExtractOrCopy(content_source, update_root, error, true) ||
        !RequireFile(game_root, "default.xex", error) ||
        !RequireFile(update_root, "default.xexp", error) ||
        !RequireFile(update_root, "Uno.xzp", error)) {
      throw std::runtime_error(error);
    }
    if (!IsSupportedTitleUpdate(update_root / "default.xexp")) {
      throw std::runtime_error("The update must be UNO Title Update 5.");
    }
    if (!CreateMenuAliases(game_root, error)) throw std::runtime_error(error);

    // ReXGlue's title-patch loader reads default.xexp from game_data_root.
    // Copy it into the newly prepared tree; the player's source stays untouched.
    fs::copy_file(update_root / "default.xexp", game_root / "default.xexp",
                  fs::copy_options::overwrite_existing);

    const auto tools = ToolFolder();
    std::wstring system(32768, L'\0');
    const auto system_size = GetSystemDirectoryW(system.data(), static_cast<UINT>(system.size()));
    if (!system_size || system_size >= system.size()) {
      throw std::runtime_error("Could not locate Windows PowerShell.");
    }
    system.resize(system_size);
    const auto powershell = fs::path(system) / "WindowsPowerShell" / "v1.0" / "powershell.exe";
    std::cout << "progress 0.20 Verifying the supplied game and update\n" << std::flush;
    std::vector<std::wstring> build_arguments{L"-NoProfile"};
    if (launcher_setup || accept_vs_license || has_flag(L"--no-tool-install-prompt"))
      build_arguments.emplace_back(L"-NonInteractive");
    build_arguments.insert(build_arguments.end(),
        {L"-ExecutionPolicy", L"Bypass", L"-File",
         (tools / "tools" / "build-uno.ps1").native(), L"-BuildRoot", staging.native()});
    if (accept_vs_license) build_arguments.emplace_back(L"-AcceptVsLicense");
    if (!launcher_setup && !accept_vs_license && !has_flag(L"--no-tool-install-prompt"))
      build_arguments.emplace_back(L"-PromptForVsLicense");
    const auto result = Run(powershell, build_arguments, tools, true);
    if (result != 0 || !fs::is_regular_file(staging / "bin" / "uno_2006.exe")) {
      throw std::runtime_error("Local compilation failed. See the build output above.");
    }
    std::ofstream marker(staging / "install-ready.txt", std::ios::binary);
    if (!marker) throw std::runtime_error("Could not write install marker.");
    marker << "UNO game files prepared\n";
    marker.close();

    fs::rename(staging, destination, ec);
    if (ec) throw std::runtime_error("Could not activate install: " + ec.message());
  } catch (const std::exception& e) {
    std::error_code cleanup_error;
    fs::remove_all(staging, cleanup_error);
    std::cerr << "UNO preparation failed: " << e.what() << "\n";
    return 6;
  }

  std::cout << "UNO prepared at " << destination.string() << "\n";
  return 0;
}

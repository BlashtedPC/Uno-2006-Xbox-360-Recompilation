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
#include <set>
#include <sstream>

#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <vector>

#include "uno_stfs.h"
#include "uno_update_check.h"

// Paths as UTF-8: path.string() throws on Windows for names outside the code page.
#ifndef UNO_PATH_UTF8
#define UNO_PATH_UTF8
inline std::string PathUtf8(const std::filesystem::path& p) {
  const auto u = p.u8string();
  return std::string(u.begin(), u.end());
}
#endif

namespace fs = std::filesystem;

namespace {

// path::string() throws when the Windows code page cannot represent a character
// in the path. Messages must never fail that way, so print paths as UTF-8.
std::string Text(const fs::path& path) {
  const auto text = path.u8string();
  return std::string(text.begin(), text.end());
}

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
        const fs::path& directory, bool wait, DWORD creation_flags = 0,
        bool release_console = false) {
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
  // The game has its own window. Let go of the command window so it closes
  // instead of sitting behind the game until it exits.
  if (release_console) FreeConsole();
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

constexpr auto kReadyMarker="UNO 2.0 game files prepared (SDK 0.16)";
bool RecognizedMarker(const fs::path& path,bool permit_legacy_repair=false) {
  std::ifstream marker(path/"install-ready.txt");
  std::string line;return marker && std::getline(marker,line) && (line==kReadyMarker||(permit_legacy_repair&&line=="UNO 2.0 game files prepared (SDK 0.15)"));
}

constexpr auto kInstallFiles=std::to_array<const char*>({
    "bin/uno_2006_tu5.exe",
    "bin/rexapp.dll",
    "bin/rexapu-sdl3.dll",
    "bin/rexapu.dll",
    "bin/rexbase.dll",
    "bin/rexfilesystem.dll",
    "bin/rexgpu-xenos-d3d12.dll",
    "bin/rexgpu-xenos-null.dll",
    "bin/rexgpu-xenos-vulkan.dll",
    "bin/rexgpu.dll",
    "bin/rexhid-sdl3.dll",
    "bin/rexhid-xinput.dll",
    "bin/rexhid.dll",
    "bin/rexkernel.dll",
    "bin/rexppc.dll",
    "bin/rexui-sdl3.dll",
    "bin/rexui.dll",
    "bin/rexxam.dll",
    "bin/rexxbdm.dll",
    "bin/SDL3.dll",
    "game/default.xex",
    "game/default.xexp",
    "game/Uno.xzp",
    "update/default.xexp",
    "update/Uno.xzp"
});
constexpr auto kOptionalInstallFiles=std::to_array<const char*>({"bin/uno_discord_provider.dll","bin/discord_partner_sdk.dll"});
bool SafeRegularFile(const fs::path& path) {
  const DWORD attr=GetFileAttributesW(path.c_str());
  return attr!=INVALID_FILE_ATTRIBUTES && !(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}
std::optional<std::string> Sha256(const fs::path& path) {
  std::ifstream in(path,std::ios::binary);
  if(!in)return {};
  BCRYPT_ALG_HANDLE alg=nullptr;
  BCRYPT_HASH_HANDLE hash=nullptr;
  std::vector<UCHAR> state;
  std::array<UCHAR,32> digest{};
  DWORD bytes=0,got=0;
  bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0;
  if(ok)ok=BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&bytes),sizeof(bytes),&got,0)>=0&&bytes>0&&bytes<=1024*1024;
  if(ok){state.resize(bytes);ok=BCryptCreateHash(alg,&hash,state.data(),bytes,nullptr,0,0)>=0;}
  std::array<char,65536> buf{};
  while(ok&&in){
    in.read(buf.data(),buf.size());const auto count=in.gcount();
    if(count>0)ok=BCryptHashData(hash,reinterpret_cast<PUCHAR>(buf.data()),static_cast<ULONG>(count),0)>=0;
  }
  if(in.bad()||(!in.eof()&&in.fail()))ok=false;
  if(ok)ok=BCryptFinishHash(hash,digest.data(),static_cast<ULONG>(digest.size()),0)>=0;
  if(hash)BCryptDestroyHash(hash);
  if(alg)BCryptCloseAlgorithmProvider(alg,0);
  if(!ok)return {};
  constexpr char hex[]="0123456789abcdef";std::string result;result.reserve(64);
  for(UCHAR b:digest){result.push_back(hex[b>>4]);result.push_back(hex[b&15]);}
  return result;
}
// A newer tools package can retain the same version string and runtime
// filenames while changing the authored title source. The publisher-pinned
// host ABI inventory identifies the exact inputs used for a local build.
// `tools` is the bundle that built the install: a staged update has its own.
std::optional<std::string> BundleIdentity(const fs::path& tools=ToolFolder()) {
  const auto inventory=tools/"tools"/"host-abi.json";
  std::error_code ec;
  if(!SafeRegularFile(inventory)||fs::file_size(inventory,ec)>1024*1024||ec)return {};
  return Sha256(inventory);
}
// A full SHA256 readiness marker can cross MAX_PATH even when the actual
// installation directory and title binary are comfortably below that limit.
// Use the extended-length Win32 form for the marker's private local I/O.
fs::path BundleMarker(const fs::path& path,const std::string& identity) {
  const auto normal=fs::absolute(path/("bundle-"+identity+".ready")).lexically_normal();
  const auto native=normal.native();
  if(native.size()<240||native.starts_with(LR"(\\?\)")) return normal;
  if(native.starts_with(LR"(\\)")) return fs::path(LR"(\\?\UNC\)"+native.substr(2));
  return fs::path(LR"(\\?\)"+native);
}
std::string BundleMarkerError(const fs::path& path,const fs::path& tools) {
  const auto identity=BundleIdentity(tools);
  if(!identity)return "UNO tools manifest is missing or damaged; extract the complete release";
  const auto marker=BundleMarker(path,*identity);
  std::error_code ec;
  if(!SafeRegularFile(marker)||fs::file_size(marker,ec)>80||ec)
    return "UNO build inputs changed; run Easy Setup or Repair UNO to rebuild";
  std::ifstream file(marker);std::string value;
  if(!std::getline(file,value)||value!=*identity)return "UNO build input marker is invalid; run Easy Setup or Repair UNO";
  return {};
}
std::string InstallReceiptError(const fs::path& root,bool verify_hashes) {
  const auto receipt=root/"install-integrity.sha256";
  std::error_code ec;
  if(!fs::exists(receipt,ec)&&!ec)
    return verify_hashes?"install-integrity.sha256 (missing integrity receipt)":"";
  if(ec||!SafeRegularFile(receipt)||fs::file_size(receipt,ec)>32768||ec)return "install-integrity.sha256 (unreadable receipt)";
  std::ifstream in(receipt);
  if(!in)return "install-integrity.sha256 (unreadable receipt)";
  std::set<std::string> seen;
  unsigned optional_count=0;
  for(std::string line;std::getline(in,line);){
    std::istringstream row(line);std::string digest,relative,extra;uintmax_t n=0;
    if(!(row>>digest>>n>>relative)||row>>extra||!n||digest.size()!=64||
       digest.find_first_not_of("0123456789abcdef")!=std::string::npos)
      return "install-integrity.sha256 (invalid entry)";
    const bool required=std::find(kInstallFiles.begin(),kInstallFiles.end(),relative)!=kInstallFiles.end();
    const bool optional=std::find(kOptionalInstallFiles.begin(),kOptionalInstallFiles.end(),relative)!=kOptionalInstallFiles.end();
    if((!required&&!optional)||!seen.insert(relative).second)return "install-integrity.sha256 (unknown or duplicate entry)";
    if(optional)++optional_count;
    const auto full=root/fs::path(relative);const DWORD parent_attr=GetFileAttributesW(full.parent_path().c_str());
    if(parent_attr==INVALID_FILE_ATTRIBUTES||parent_attr&FILE_ATTRIBUTE_REPARSE_POINT||!SafeRegularFile(full)||
       fs::file_size(full,ec)!=n||ec)return relative+" (size or file type differs from install receipt)";
    if(verify_hashes){const auto actual=Sha256(full);if(!actual||*actual!=digest)return relative+" (SHA-256 differs from install receipt)";}
  }
  if(in.bad()||seen.size()!=kInstallFiles.size()+optional_count||(optional_count!=0&&optional_count!=kOptionalInstallFiles.size()))
    return "install-integrity.sha256 (incomplete inventory)";
  return {};
}
std::string ReadyError(const fs::path& path,bool verify_hashes=false,const fs::path& tools=ToolFolder()) {
  if(!RecognizedMarker(path))return "install-ready.txt (missing or invalid UNO 2.0 marker)";
  for(const auto* file : kInstallFiles) {
    std::error_code ec;const auto full=path/file;
    if(!fs::is_regular_file(full,ec)||ec||fs::file_size(full,ec)==0||ec)return file;
  }
  if(const auto problem=BundleMarkerError(path,tools);!problem.empty())return problem;
  return InstallReceiptError(path,verify_hashes);
}
bool Ready(const fs::path& path,bool verify_hashes=false,const fs::path& tools=ToolFolder()){return ReadyError(path,verify_hashes,tools).empty();}
bool Repairable(const fs::path& path,bool launcher_setup,bool explicit_repair) {
  const DWORD attr=GetFileAttributesW(path.c_str());
  if(attr==INVALID_FILE_ATTRIBUTES || !(attr&FILE_ATTRIBUTE_DIRECTORY) || (attr&FILE_ATTRIBUTE_REPARSE_POINT))return false;
  const bool managed=launcher_setup && _wcsicmp(path.filename().c_str(),L"uno-local-v200")==0;
  std::error_code ec;
  return (managed||explicit_repair)&&RecognizedMarker(path,true)&&fs::is_directory(path/"game",ec)&&!ec&&fs::is_directory(path/"update",ec)&&!ec&&fs::is_directory(path/"bin",ec)&&!ec;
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
      error = "Symbolic links are not accepted: " + Text(it->path());
      return false;
    }
    if (fs::is_directory(status)) {
      fs::create_directories(target, ec);
    } else if (fs::is_regular_file(status)) {
      fs::create_directories(target.parent_path(), ec);
      if (!ec) fs::copy_file(it->path(), target, fs::copy_options::none, ec);
    } else {
      error = "Unsupported game file: " + Text(it->path());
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
    error = "Input is not a game folder or STFS package: " + Text(input);
    return false;
  }
  try {
    uno_stfs::StfsReader reader(input);
    if (title_update && !reader.IsTitleUpdatePackage(0x584107F3)) {
      error = reader.TitleUpdateProblem(0x584107F3);
      return false;
    }
    const auto entries = reader.ListEntries();
    reader.Extract(entries, output);
  } catch (const std::exception& e) {
    error = "Could not extract " + Text(input.filename()) + ": " + e.what();
    return false;
  }
  return true;
}

bool RequireFile(const fs::path& root, const char* name, std::string& error) {
  std::error_code ec;
  if (!fs::is_regular_file(root / name, ec) || ec) {
    error = "Required file is missing: " + Text(root / name);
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
    const auto filename = PathUtf8(it->path().filename());
    std::string lower = filename;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower.rfind("menu", 0) != 0 || it->path().extension() != ".swf") continue;
    const auto alias = root / fs::u8path("en_" + filename);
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
    const auto tag = PathUtf8(it->path().filename());
    const auto version = uno_update::ParseVersion(tag);
    if (!version || *version <= best || !it->is_directory(ec) || ec) continue;
    const auto path = it->path();
    if (!fs::is_regular_file(path / "update-ready.txt", ec) || ec ||
        !fs::is_regular_file(path / "tools/uno_2006_prepare.exe", ec) || ec ||
        !Ready(path / "prepared", false, path / "tools")) {
      ec.clear();
      continue;
    }
    best = *version;
    result = path;
  }
  return result;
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

// The game's "Update and Restart" button: wait for the game to close, check for
// the new release right away with a visible progress window, then start UNO again.
int UpdateAndRestart(const fs::path& root, const fs::path& prepared, const std::wstring& pid) {
  if (const auto id = static_cast<DWORD>(_wtoi(pid.c_str()))) {
    if (const HANDLE game = OpenProcess(SYNCHRONIZE, FALSE, id)) {
      WaitForSingleObject(game, 60000);
      CloseHandle(game);
    }
  }
  const auto home = ToolFolder();
  const auto script = home / "tools/standalone-update.ps1";
  std::wstring system(32768, L'\0');
  const auto size = GetSystemDirectoryW(system.data(), static_cast<UINT>(system.size()));
  if (size && size < system.size() && fs::is_regular_file(script)) {
    system.resize(size);
    const auto ps = fs::path(system) / "WindowsPowerShell/v1.0/powershell.exe";
    const std::wstring version(uno_update::kVersion.begin(), uno_update::kVersion.end());
    std::cout << "Updating UNO. Keep this window open; the game restarts when it is ready.\n";
    try {
      Run(ps, {L"-NoProfile", L"-NonInteractive", L"-ExecutionPolicy", L"Bypass",
               L"-File", script.native(), L"-Root", root.native(), L"-Prepared", prepared.native(),
               L"-CurrentVersion", version, L"-Now"}, home, true);
    } catch (const std::exception& error) {
      std::cerr << error.what() << '\n';
    }
  }
  return Run(home / "uno_2006_prepare.exe",
             {L"--play", L"--out=" + prepared.native(), L"--standalone-update-root=" + root.native()},
             home, false);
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
  if (first == L"--verify-install") {
    if(output.empty()){std::cerr<<"Specify --out=PATH.\n";return 2;}
    const auto error=ReadyError(fs::absolute(output).lexically_normal(),!has_flag(L"--quick"));
    if(!error.empty()){std::cerr<<"UNO installation needs repair: "<<error<<"\n";return 8;}
    std::cout<<"UNO installation verified.\n";return 0;
  }
  if (first == L"--update-restart") {
    const fs::path root = Argument(argc, argv, L"standalone-update-root");
    if (output.empty() || root.empty()) return 2;
    return UpdateAndRestart(root, output, Argument(argc, argv, L"wait-pid"));
  }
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
      if (const auto problem=ReadyError(path);!problem.empty()) throw std::runtime_error("UNO installation is incomplete: " + problem + ". Run Easy Setup again to repair this recognized installation; existing files are retained.");
      SetEnvironmentVariableW(L"UNO_SETTINGS_TOOL_ROOT", ToolFolder().c_str());
      std::vector<std::wstring> arguments{
          L"--title.game_root=" + (path / "game").native(),
          L"--title.update_root=" + (path / "update").native(),
          L"--title.metadata_root=" + (path / "game").native()};
      if (!launcher_play) {
        auto envpath=[](const wchar_t* key){std::wstring value(32768,L'\0');const auto n=GetEnvironmentVariableW(key,value.data(),static_cast<DWORD>(value.size()));if(!n||n>=value.size())return fs::path{};value.resize(n);return fs::path(value);};
        auto root=envpath(L"REX_USER_DATA_ROOT");
        if(root.empty()){
          PWSTR docs=nullptr;
          if(FAILED(SHGetKnownFolderPath(FOLDERID_Documents,KF_FLAG_DEFAULT,nullptr,&docs))||!docs)throw std::runtime_error("Could not locate your Documents folder.");
          const fs::path documents(docs);CoTaskMemFree(docs);root=documents/L"uno_2006";
          std::error_code status;if(!fs::exists(root,status)&&!status&&fs::is_directory(documents/L"uno_2006_tu5",status))root=documents/L"uno_2006_tu5";
        }
        auto local=envpath(L"LOCALAPPDATA");if(!root.is_absolute()||root==root.root_path()||!local.is_absolute())throw std::runtime_error("UNO needs absolute settings/save folders.");
        const auto settings=local/L"UNO-Recomp-Settings";
        const auto legacy=settings/L"uno_2006.toml",cfg=settings/L"uno_2006-v2.toml";
        std::error_code make_error;fs::create_directories(settings,make_error);if(make_error)throw std::runtime_error("Could not create the UNO settings folder.");
        SetEnvironmentVariableW(L"UNO_LEGACY_SETTINGS_FILE",legacy.c_str());SetEnvironmentVariableW(L"UNO_V2_SETTINGS_FILE",cfg.c_str());
        arguments.emplace_back(L"--app.root="+root.native());arguments.emplace_back(L"--app.user_root="+root.native());
        arguments.emplace_back(L"--app.cache_root="+(root/L"cache-v2").native());arguments.emplace_back(L"--app.log_root="+(root/L"logs").native());
        arguments.emplace_back(L"--app.config_file="+cfg.native());
      }else{SetEnvironmentVariableW(L"UNO_LEGACY_SETTINGS_FILE",nullptr);SetEnvironmentVariableW(L"UNO_V2_SETTINGS_FILE",nullptr);}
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
                       exe.parent_path(), true, CREATE_NO_WINDOW, true);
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
      // Lets the game offer "Update and Restart" on a standalone install.
      if (!launcher_play) {
        const fs::path forwarded = Argument(argc, argv, L"standalone-update-root");
        SetEnvironmentVariableW(L"UNO_UPDATE_TOOL", (ToolFolder() / "uno_2006_prepare.exe").c_str());
        SetEnvironmentVariableW(L"UNO_UPDATE_PREPARED", path.c_str());
        SetEnvironmentVariableW(L"UNO_UPDATE_ROOT",
                                (forwarded.empty() ? path / ".standalone-updates" : forwarded).c_str());
      } else {
        SetEnvironmentVariableW(L"UNO_UPDATE_TOOL", nullptr);
      }
      return Run(path / "bin" / "uno_2006_tu5.exe", arguments, path / "bin", true, 0, true);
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
  const auto build_identity=BundleIdentity();
  if(!build_identity){std::cerr<<"UNO tools manifest is missing or damaged; extract the complete release.\n";return 6;}
  bool repair_existing=false;
  const bool explicit_repair=has_flag(L"--repair-existing");
  if (fs::exists(destination, ec) || ec) {
    if (!ec && Ready(destination,true)) {
      std::cout << "progress 1 UNO is already built on this PC\n";
      return 0;
    }
    if(!ec&&Repairable(destination,launcher_setup,explicit_repair)) {
      repair_existing=true;
      std::cout << "Repairing recognized UNO installation (" << ReadyError(destination,true) << "). The existing folder and player data are retained until the new build succeeds.\n";
    } else {
      std::cerr << "Refusing to replace unknown or unrecognized existing install: " << Text(destination) << "\n";
      return 3;
    }
  }

  const auto parent = destination.parent_path();
  // The launcher action can open the folder as soon as Easy Setup finishes,
  // even before the first launch. Standalone creates its own DLC sibling.
  if (launcher_play || launcher_setup) {
    std::error_code optional;
    fs::create_directories(parent / "Avatars", optional);
    fs::create_directories(parent / "DLC" / "Mods", optional);
  }
  fs::create_directories(parent, ec);
  if (ec) {
    std::cerr << "Could not create install parent: " << ec.message() << "\n";
    return 4;
  }
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto staging = parent / (destination.filename().native() + L".staging-" +
                                 std::to_wstring(stamp));
  if (!fs::create_directory(staging, ec) || ec) {
    std::cerr << "Could not create unique staging directory: " << ec.message() << "\n";
    return 5;
  }

  const auto game_root = staging / "game";
  const auto update_root = staging / "update";
  std::string error;
  bool build_started = false;
  try {
    // Check the update first: a wrong file then fails before the game is extracted.
    if (fs::is_regular_file(content_source)) {
      const uno_stfs::StfsReader update(content_source, false);
      if (!update.IsTitleUpdatePackage(0x584107F3))
        throw std::runtime_error(update.TitleUpdateProblem(0x584107F3));
    }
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
    build_started = true;
    const auto result = Run(powershell, build_arguments, tools, true);
    if (result != 0 || !fs::is_regular_file(staging / "bin" / "uno_2006_tu5.exe")) {
      throw std::runtime_error("Local compilation failed. See the build output above.");
    }
    if(BundleIdentity()!=build_identity)throw std::runtime_error("UNO build inputs changed during setup; previous installation was retained.");
    {
      std::ofstream bundle_marker(BundleMarker(staging,*build_identity),std::ios::binary);
      if(!bundle_marker)throw std::runtime_error("Could not write build input marker.");
      bundle_marker<<*build_identity<<'\n';
      bundle_marker.close();
      if(!bundle_marker)throw std::runtime_error("Could not finish build input marker.");
    }
    std::ofstream marker(staging / "install-ready.txt", std::ios::binary);
    if (!marker) throw std::runtime_error("Could not write install marker.");
    marker << kReadyMarker << '\n';
    marker.close();
    if(const auto missing=ReadyError(staging,true);!missing.empty())throw std::runtime_error("Prepared staging is incomplete: "+missing);
    const auto backup=parent/(destination.filename().native()+L".repair-backup-"+std::to_wstring(stamp));
    if(repair_existing) {
      // Rerun admission immediately before renaming the exact managed sibling.
      if(!Repairable(destination,launcher_setup,explicit_repair)||Ready(destination,true))
        throw std::runtime_error("Install changed while repair was building; existing folder left untouched.");
      if(fs::exists(backup,ec)||ec)throw std::runtime_error("Repair backup path already exists; no existing install was changed.");
      fs::rename(destination,backup,ec);
      if(ec)throw std::runtime_error("Could not preserve existing install for repair: "+ec.message());
    }
    fs::rename(staging, destination, ec);
    if(ec) {
      const auto activation_error=ec.message();
      if(repair_existing) {
        std::error_code rollback;fs::rename(backup,destination,rollback);
        if(rollback)throw std::runtime_error("Activation failed: "+activation_error+". Existing files retained at "+Text(backup)+"; could not restore original path: "+rollback.message());
      }
      throw std::runtime_error("Could not activate install: "+activation_error);
    }
    if(repair_existing)std::cout << "Repair complete. Previous install kept at " << Text(backup) << '\n';
  } catch (const std::exception& e) {
    // Keep the two output streams in order, so the reason is the last line.
    std::cout << std::flush;
    if (build_started) {
      std::cerr << "Failed staging retained for diagnostics: " << Text(staging) << '\n';
    } else {
      // Nothing was compiled: it holds only copies of the player's files.
      std::error_code cleanup;
      fs::remove_all(staging, cleanup);
    }
    std::cerr << "UNO preparation failed: " << e.what() << std::endl;
    return 6;
  }

  std::cout << "UNO prepared at " << Text(destination) << "\n";
  return 0;
}



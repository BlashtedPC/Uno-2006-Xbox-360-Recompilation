#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>
#include "uno_stfs.h"
#ifdef UNO_SETUP_EMBEDDED
#include <jni.h>
#endif
namespace fs = std::filesystem;
namespace {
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
                   std::string& error, bool title_update = false, bool embedded = false) {
  std::error_code ec;
  if (!embedded && fs::is_directory(input, ec) && !ec) return CopyFolder(input, output, error);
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
    if (embedded && !title_update && !reader.IsArcadeGamePackage(0x584107F3)) {
      error = "Select the Xbox 360 UNO game package.";
      return false;
    }
    const auto entries = reader.ListEntries();
    if (embedded) {
      uint64_t total = 0;
      for (const auto& entry : entries) if (!entry.directory) total += entry.size;
      if (entries.size() > 4096 || total > 512ull * 1024 * 1024)
        throw std::runtime_error("UNO package exceeds the setup extraction limit.");
    }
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
}

namespace {
void PrepareUno(const fs::path& game_package, const fs::path& update_package,
                const fs::path& stage_path, bool embedded) {
    const auto stage = fs::absolute(stage_path).lexically_normal();
    const auto source = fs::canonical(game_package), patch = fs::canonical(update_package);
    std::string error;
    if (embedded && (stage != fs::canonical(stage) || source != game_package || patch != update_package))
      throw std::runtime_error("Setup paths must stay inside a fresh private job.");
    if (!fs::is_directory(stage) || !fs::is_empty(stage))
      throw std::runtime_error("Staging must be an empty directory.");
    for (auto current = stage; !current.empty();) {
      if (current == source || current == patch)
        throw std::runtime_error("Staging must be outside your source folders.");
      auto parent = current.parent_path();
      if (parent == current) break;
      current = std::move(parent);
    }
    const auto game = stage/"game", upd = stage/"update";
    fs::create_directory(game); fs::create_directory(upd);
    if (!ExtractOrCopy(source,game,error,false,embedded) || !ExtractOrCopy(patch,upd,error,true,embedded) ||
        !RequireFile(game,"default.xex",error) || !RequireFile(game,"Uno.xzp",error) ||
        !RequireFile(upd,"default.xexp",error) || !RequireFile(upd,"Uno.xzp",error))
      throw std::runtime_error(error);
    if (!IsSupportedTitleUpdate(upd/"default.xexp"))
      throw std::runtime_error("The update must be UNO Title Update 5.");
    if (!CreateMenuAliases(game,error)) throw std::runtime_error(error);
    fs::copy_file(upd/"default.xexp",game/"default.xexp",fs::copy_options::overwrite_existing);
}
}
#ifdef UNO_SETUP_EMBEDDED
extern "C" JNIEXPORT jstring JNICALL
Java_com_blashted_unorecomp_setup_LocalUnoInputs_extract(JNIEnv* env, jclass, jstring value) {
  if (!value) return env->NewStringUTF("Missing private setup job.");
  const char* path = env->GetStringUTFChars(value, nullptr);
  if (!path) return nullptr;
  struct Release {JNIEnv* env; jstring value; const char* path;
    ~Release() {env->ReleaseStringUTFChars(value,path);}
  } release{env,value,path};
  try {
    const fs::path given(path);
    if (!given.is_absolute()) throw std::runtime_error("Setup job path is not absolute.");
    // Android can name the same sandbox via /data/data and /data/user/0.
    const fs::path job=fs::canonical(given);
    if (!fs::is_directory(job)) throw std::runtime_error("The private setup job doesn't exist.");
    const auto source=job/"uno.stfs", update=job/"tu5.stfs", owned=job/"owned";
    if (!fs::is_regular_file(fs::symlink_status(source)) ||
        !fs::is_regular_file(fs::symlink_status(update)))
      throw std::runtime_error("The two copied UNO input files aren't regular files.");
    if (!fs::create_directory(owned)) throw std::runtime_error("The private output directory already exists.");
    PrepareUno(source,update,owned,true);
    return env->NewStringUTF("");
  } catch (const std::exception& e) {
    std::string reason=e.what();
    if (reason.size()>320) reason.resize(320);
    for(auto& c:reason) if(static_cast<unsigned char>(c)<32 || static_cast<unsigned char>(c)>=127) c='?';
    return env->NewStringUTF(reason.c_str());
  } catch (...) {return env->NewStringUTF("Unexpected error while extracting UNO.");}
}
#else
#if defined(_WIN32)
int wmain(int argc,wchar_t** argv) {
#else
int main(int argc,char** argv) {
#endif
  if (argc != 4) {
    std::cerr << "Usage: uno_2006_prepare GAME_OR_FOLDER TU5_OR_FOLDER STAGING_DIRECTORY\n";
    return 2;
  }
  try {
    PrepareUno(argv[1],argv[2],argv[3],false);
    return 0;
  } catch(const std::exception& e) {
    std::cerr << "UNO preparation failed: " << e.what() << '\n';
    return 6;
  }
}
#endif

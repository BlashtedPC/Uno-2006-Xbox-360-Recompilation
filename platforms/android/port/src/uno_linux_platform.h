#pragma once
#ifndef _WIN32
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fcntl.h>
#include <string>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <string_view>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
namespace uno::linux_platform {
struct Fd {
  int value = -1;
  Fd(const Fd&) = delete;
  explicit Fd(int n) : value(n) {}
  ~Fd() { if (value >= 0) close(value); }
};
struct FileLock {
  Fd fd;
  bool acquired;
  explicit FileLock(const std::filesystem::path& path)
    : fd(open(path.c_str(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600)),
      acquired(false) {
    struct stat info{};
    acquired = fd.value >= 0 && fstat(fd.value, &info) == 0 &&
               S_ISREG(info.st_mode) && flock(fd.value, LOCK_EX | LOCK_NB) == 0;
  }
};
inline bool ReplaceFile(const std::filesystem::path& path, std::string_view bytes) {
  auto name = (path.parent_path() / ".uno-write-XXXXXX").string();
  std::vector<char> temp(name.begin(), name.end());
  temp.push_back('\0');
  Fd fd(mkostemp(temp.data(), O_CLOEXEC));
  if (fd.value < 0) return false;
  while (!bytes.empty()) {
    const auto count = write(fd.value, bytes.data(), bytes.size());
    if (count < 0 && errno == EINTR) continue;
    if (count <= 0) { unlink(temp.data()); return false; }
    bytes.remove_prefix(static_cast<size_t>(count));
  }
  if (fsync(fd.value) != 0 || rename(temp.data(), path.c_str()) != 0) {
    unlink(temp.data()); return false;
  }
  Fd parent(open(path.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (parent.value >= 0) fsync(parent.value);
  return true;
}
inline bool OpenUri(const std::string& uri) {
  if (!uri.starts_with("file://") && !uri.starts_with("https://")) return false;
  char program[] = "xdg-open";
  char* args[]{program, const_cast<char*>(uri.c_str()), nullptr};
  pid_t child = 0;
  if (posix_spawnp(&child, program, nullptr, nullptr, args, ::environ) != 0) return false;
  auto reap = [child] { while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {} };
  try { std::thread(reap).detach(); } catch (...) { reap(); }
  return true;
}
inline bool OpenFolder(const std::filesystem::path& path) {
  if (!path.is_absolute()) return false;
  std::string uri = "file://";
  constexpr char hex[] = "0123456789ABCDEF";
  for (const unsigned char c : path.native()) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '/' || c == '-' || c == '_' || c == '.' || c == '~')
      uri.push_back(char(c));
    else { uri.push_back('%'); uri.push_back(hex[c >> 4]); uri.push_back(hex[c & 15]); }
  }
  return OpenUri(uri);
}
}
#endif

#pragma once

#include <array>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>
#include "../thirdparty/rexglue_guide/third_party/nlohmann/json.hpp"

namespace uno_update {

inline constexpr std::string_view kVersion = "2.5.1";
using Version = std::array<unsigned, 3>;
inline constexpr Version kCurrent{2, 4, 0};
static_assert(kVersion == "2.4.0", "set kCurrent to the same release as kVersion");

inline std::optional<Version> ParseVersion(std::string_view tag) {
  if (!tag.starts_with('v')) return std::nullopt;
  tag.remove_prefix(1);
  Version result{};
  for (size_t i = 0; i < result.size(); ++i) {
    const auto dot = tag.find('.');
    const bool last = i + 1 == result.size();
    if (last != (dot == std::string_view::npos)) return std::nullopt;
    const auto part = tag.substr(0, dot);
    if (part.empty() || part.size() > 6 || (part.size() > 1 && part[0] == '0')) return std::nullopt;
    if (part[0] < '0' || part[0] > '9') return std::nullopt;
    const auto parsed = std::from_chars(part.data(), part.data() + part.size(), result[i]);
    if (parsed.ec != std::errc{} || parsed.ptr != part.data() + part.size()) return std::nullopt;
    if (!last) tag.remove_prefix(dot + 1);
  }
  return result;
}

struct HttpHandle {
  HINTERNET value;
  explicit HttpHandle(HINTERNET value_in) : value(value_in) {}
  HttpHandle(const HttpHandle&) = delete;
  HttpHandle& operator=(const HttpHandle&) = delete;
  ~HttpHandle() { if (value) WinHttpCloseHandle(value); }
};

inline std::optional<std::string> LatestReleaseBody() {
  HttpHandle client(WinHttpOpen(L"UNO-Recomp-Release-Check/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
  if (!client.value) return {};
  if (!WinHttpSetTimeouts(client.value, 1500, 1500, 1500, 1800)) return {};
  HttpHandle host(WinHttpConnect(client.value, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0));
  if (!host.value) return {};
  HttpHandle request(WinHttpOpenRequest(host.value, L"GET",
      L"/repos/BlashtedPC/Uno-2006-Xbox-360-Recompilation/releases/latest",
      nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
  if (!request.value) return {};
  DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
  if (!WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects))) return {};
  constexpr wchar_t headers[] = L"Accept: application/vnd.github+json\r\n";
  if (!WinHttpSendRequest(request.value, headers, DWORD(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
      !WinHttpReceiveResponse(request.value, nullptr)) return {};
  DWORD status = 0, length = sizeof(status);
  if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
      WINHTTP_HEADER_NAME_BY_INDEX, &status, &length, WINHTTP_NO_HEADER_INDEX) || status != 200) return {};

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
  std::array<char, 4096> buffer{};
  std::string body;
  while (std::chrono::steady_clock::now() < deadline) {
    DWORD bytes = 0;
    if (!WinHttpReadData(request.value, buffer.data(), static_cast<DWORD>(buffer.size()), &bytes)) return {};
    if (!bytes) return body;
    if (body.size() + bytes > 512 * 1024) return {};
    body.append(buffer.data(), bytes);
  }
  return {};
}

inline std::optional<std::string> NewWindowsRelease(std::string_view body) {
  const auto release = nlohmann::json::parse(body, nullptr, false);
  if (!release.is_object() || release.value("draft", true) || release.value("prerelease", true)) return {};
  const auto tag = release.value("tag_name", std::string{});
  const auto latest = ParseVersion(tag);
  if (!latest || *latest <= kCurrent) return {};
  const auto assets = release.find("assets");
  if (assets == release.end() || !assets->is_array()) return {};
  const std::string name = "UnoRecomp-" + tag + "-Windows-x64.zip";
  for (const auto& asset : *assets) {
    if (asset.is_object() && asset.value("name", std::string{}) == name &&
        asset.value("state", std::string{}) == "uploaded" && asset.value("size", uint64_t(0)) > 0) return tag;
  }
  return {};
}

inline bool UnderRecompLauncher() {
  return GetEnvironmentVariableW(L"RECOMPLAUNCHER_DATA", nullptr, 0) != 0 ||
         GetEnvironmentVariableW(L"RECOMPLAUNCHER", nullptr, 0) != 0;
}

inline void Check(const std::filesystem::path& marker, bool manual) noexcept {
  try {
    if (!manual) {
      if (marker.empty()) return;
      std::error_code error;
      const auto last = std::filesystem::last_write_time(marker, error);
      const auto now = std::filesystem::file_time_type::clock::now();
      if (!error && last <= now && now - last < std::chrono::hours(24)) return;
      std::ofstream stamp(marker, std::ios::trunc);
      stamp << kVersion << '\n';
      stamp.close();
    }
    const auto body = LatestReleaseBody();
    if (!body) {
      if (manual) MessageBoxW(nullptr, L"Couldn't check GitHub for updates. Try again later.", L"UNO updates", MB_OK);
      return;
    }
    const auto tag = NewWindowsRelease(*body);
    if (!tag) {
      if (manual) MessageBoxW(nullptr, L"No newer stable Windows tools ZIP was found.", L"UNO updates", MB_OK);
      return;
    }
    const std::wstring version(tag->begin(), tag->end());
    const std::wstring message = L"UNO " + version +
        L" is available. Open its GitHub release to download the new Windows tools ZIP?\n\n"
        L"Nothing will be installed automatically.";
    if (MessageBoxW(nullptr, message.c_str(), L"UNO update available",
                    MB_YESNO | MB_ICONINFORMATION | MB_DEFBUTTON2) == IDYES) {
      const std::wstring url =
          L"https://github.com/BlashtedPC/Uno-2006-Xbox-360-Recompilation/releases/tag/" + version;
      ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
  } catch (...) {
    // An unavailable service or malformed response never prevents play.
  }
}

}  // namespace uno_update

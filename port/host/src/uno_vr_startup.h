#pragma once
#include <charconv>
#include <istream>
#include <string>
#include <string_view>

namespace uno::vr {
struct StartupOptions {
  bool enabled = false;
  std::wstring mode = L"controller";
  int dwell = 1250;
};
inline std::string_view Trim(std::string_view v) {
  const auto first = v.find_first_not_of(" \r\t");
  if (first == std::string_view::npos) return {};
  return v.substr(first, v.find_last_not_of(" \r\t") - first + 1);
}
// Reads only the three flat, explicitly whitelisted settings written by
// RecompLauncher and the standalone editor. Unknown values are inert.
inline StartupOptions ReadOptions(std::istream& in) {
  StartupOptions o;
  std::string l;
  unsigned seen = 0;
  for (unsigned row = 0; row < 8192 && std::getline(in, l); ++row) {
    if (row == 0 && l.starts_with("\xef\xbb\xbf")) l.erase(0, 3);
    auto v = Trim(l);
    if (v.empty() || v.front() == '#') continue;
    if (v.front() == '[') break;
    const auto equals = v.find('=');
    if (equals == std::string_view::npos) continue;
    const auto key = Trim(v.substr(0, equals));
    auto value = Trim(v.substr(equals + 1));
    value = Trim(value.substr(0, value.find('#')));
    if (key == "uno_vr_enabled") {
      if (seen & 1) return {};
      seen |= 1;
      o.enabled = value == "true";
    } else if (key == "uno_vr_input_mode") {
      if (seen & 2) return {};
      seen |= 2;
      if (value == "\"hands\"" || value == "'hands'") o.mode = L"hands";
      if (value == "\"gaze\"" || value == "'gaze'") o.mode = L"gaze";
    } else if (key == "uno_vr_gaze_dwell_ms") {
      if (seen & 4) return {};
      seen |= 4;
      int parsed = 0;
      const auto [tail, ec] = std::from_chars(value.data(), value.data() + value.size(), parsed);
      if (ec == std::errc{} && tail == value.data() + value.size() && parsed >= 750 && parsed <= 5000)
        o.dwell = parsed;
    }
  }
  return o;
}
}


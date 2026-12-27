#pragma once
#include <algorithm>
#include <filesystem>
#include <string>
#include <rex/settings_registry.h>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
namespace uno::vr015 {
inline std::wstring Arguments(DWORD pid,std::string_view mode,int dwell) {
  std::wstring args=L"--pid "+std::to_wstring(pid);
  if(mode=="hands")args+=L" --hands";
  else if(mode=="gaze")args+=L" --gaze "+std::to_wstring(std::clamp(dwell,750,5000));
  return args;
}
inline bool Launch() {
  const auto enabled=REX_SETTINGS().Find("uno.vr_enabled");
  if(!enabled||enabled.value()->GetText()!="true")return false;
  const auto* root=_wgetenv(L"UNO_SETTINGS_TOOL_ROOT");
  if(!root||!*root)return false;
  const std::filesystem::path base(root);
  if(!base.is_absolute()||base==base.root_path())return false;
  const auto helper=base/L"vr"/L"UnoVrScreen.exe";
  std::error_code ec;
  if(!std::filesystem::is_regular_file(helper,ec)||ec)return false;
  const auto mode=REX_SETTINGS().Find("uno.vr_input_mode");
  const auto dwell=REX_SETTINGS().Find("uno.vr_gaze_dwell_ms");
  auto cmd=L"\""+helper.native()+L"\" "+Arguments(GetCurrentProcessId(),mode?mode.value()->GetText():"controller",dwell?std::atoi(dwell.value()->GetText().c_str()):1250);
  STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
  if(!CreateProcessW(helper.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,base.c_str(),&si,&pi))return false;
  CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
  return true;
}
}
#endif

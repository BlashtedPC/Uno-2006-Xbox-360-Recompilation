#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
namespace uno::android_tutorial {
struct Owner {
  uint64_t id{};
  bool online=false;
  explicit operator bool() const{return id!=0;}
};
inline std::filesystem::path Marker(const std::filesystem::path& data,Owner owner){
  if(!owner||!data.is_absolute()||data==data.root_path())return {};
  return data/"userdata"/"TutorialPrefs"/((owner.online?"online-":"offline-")+std::to_string(owner.id)+".dismissed");
}
inline bool ValidMarker(const std::filesystem::path& p){
  if(p.empty())return false;
  std::error_code ec;if(!std::filesystem::is_regular_file(std::filesystem::symlink_status(p,ec))||ec||std::filesystem::file_size(p,ec)!=2||ec)return false;
  std::ifstream f(p,std::ios::binary);char b[2]{};return bool(f.read(b,2))&&b[0]=='1'&&b[1]=='\n';
}
inline bool Dismissed(const std::filesystem::path& data,Owner owner){
  return ValidMarker(Marker(data,owner));
}
inline bool Remember(const std::filesystem::path& data,Owner owner){
  const auto p=Marker(data,owner);if(p.empty())return false;
  std::error_code ec;std::filesystem::create_directories(p.parent_path(),ec);if(ec)return false;
  if(Dismissed(data,owner))return true;
  if(std::filesystem::exists(p,ec)||ec)return false;
  // Profile-specific, original explicit dismissal; no gameplay state is changed.
  const auto scratch=p.string()+".new";
  // A killed app can leave a profile-specific pending marker. On another
  // explicit dismissal, recover a complete pending write, or replace a
  // partial regular scratch file. Never follow a link or replace a final marker.
  const auto status=std::filesystem::symlink_status(scratch,ec);
  if(ec && ec!=std::errc::no_such_file_or_directory)return false;
  ec.clear();
  if(std::filesystem::exists(status)){
    if(!std::filesystem::is_regular_file(status))return false;
    if(ValidMarker(scratch)){
      std::filesystem::rename(scratch,p,ec);return !ec;
    }
    if(!std::filesystem::remove(scratch,ec)||ec)return false;
  }
  {std::ofstream f(scratch,std::ios::binary);f<<"1\n";f.flush();if(!f){std::filesystem::remove(scratch,ec);return false;}}
  std::filesystem::rename(scratch,p,ec);if(ec){std::filesystem::remove(scratch,ec);return false;}
  return true;
}
}

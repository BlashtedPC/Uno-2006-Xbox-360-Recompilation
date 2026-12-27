#pragma once
#include <filesystem>
#include <vector>
namespace uno::dlc_paths {
namespace fs=std::filesystem;
struct Folder {fs::path path;bool legacy=false;};
struct Plan {
 fs::path preferred,alternate,legacy;
};
inline Plan For(const fs::path& root) {
 if(root.filename()=="DLC_Mods"){
   const auto legacy=root.parent_path()/"DLC";
   return {root,legacy/"Mods",legacy};
 }
 return {root/"Mods",root.parent_path()/"DLC_Mods",root};
}
inline bool RealDirectory(const fs::path& p) {
 std::error_code ec;return fs::symlink_status(p,ec).type()==fs::file_type::directory&&!ec;
}
inline bool SameDirectory(const fs::path& a,const fs::path& b){
 if(a.lexically_normal()==b.lexically_normal())return true;
 std::error_code ec;return fs::equivalent(a,b,ec)&&!ec;
}
inline std::vector<Folder> Existing(const Plan& plan) {
 std::vector<Folder> dirs;
 for(const Folder& f:{Folder{plan.preferred,false},Folder{plan.alternate,false},Folder{plan.legacy,true}}){
  if(!RealDirectory(f.path))continue;
  bool duplicate=false;for(const auto& old:dirs)duplicate|=SameDirectory(old.path,f.path);
  if(!duplicate)dirs.push_back(f);
 }
 return dirs;
}
inline bool SkipLegacyContainer(const fs::path& path,const Plan& plan) {
 // The parent folder contains old direct deck installs alongside the newer
 // Mods directory. Never treat that container as a single unpacked deck.
 return path.filename()=="Mods"||SameDirectory(path,plan.preferred)||SameDirectory(path,plan.alternate);
}
}

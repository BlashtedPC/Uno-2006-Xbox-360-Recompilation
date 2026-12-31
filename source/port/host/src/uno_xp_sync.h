#pragma once
// Per-device XP ledger in the player's existing synchronized saves directory.
// No server credentials, networking, achievements or competitive score authority.
#include "uno_playtime_core.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
// Paths as UTF-8: path.string() throws on Windows for names outside the code page.
#ifndef UNO_PATH_UTF8
#define UNO_PATH_UTF8
inline std::string PathUtf8(const std::filesystem::path& p) {
  const auto u = p.u8string();
  return std::string(u.begin(), u.end());
}
#endif

namespace uno::xp_sync {
namespace fs=std::filesystem;
constexpr uint64_t kLimit=32ull*1024*1024;
constexpr unsigned kMatchesXp=100,kChallengeXp=300,kMaxDevices=64;
struct Rules {unsigned cap,first_reward,last_reward;};
inline bool DeviceId(std::string_view id) {
  return id.size()==32 && std::all_of(id.begin(),id.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
}
inline std::optional<std::string> Read(const fs::path& f,bool missing_ok=false) {
  std::error_code e; const auto st=fs::symlink_status(f,e);
  if(e==std::errc::no_such_file_or_directory || (!e&&!fs::exists(st)))return missing_ok?std::optional<std::string>(""):std::nullopt;
  if(e||!fs::is_regular_file(st)||fs::is_symlink(st))return {};
  const auto size=fs::file_size(f,e); if(e||size>kLimit)return {};
  std::ifstream in(f,std::ios::binary);std::string b(size,'\0');
  if(!in || (size&&!in.read(b.data(),static_cast<std::streamsize>(size))))return {};
  if(in.peek()!=std::char_traits<char>::eof())return {};
  return b;
}
inline bool WriteExclusive(const fs::path& f,std::string_view bytes) {
  std::error_code e; fs::create_directories(f.parent_path(),e);if(e)return false;
#ifdef _WIN32
  FILE* h=nullptr; if(_wfopen_s(&h,f.c_str(),L"wbx")!=0)return false;
#else
  auto* h=std::fopen(f.c_str(),"wbx");
#endif
  if(!h)return false;
  const bool wrote=std::fwrite(bytes.data(),1,bytes.size(),h)==bytes.size();
  const bool closed=std::fclose(h)==0;
  return wrote&&closed;
}
// A crash can leave a syntactically valid prefix without its newline.
 // Preserve those bytes, but prevent a later append from committing that
 // interrupted record merely by adding a newline.
inline bool AppendRecords(const fs::path& path,std::string_view records) {
  if(records.empty()||records.back()!='\n')return false;
  std::error_code error;
  auto status=fs::symlink_status(path,error);
  const bool missing=error==std::errc::no_such_file_or_directory || (!error&&!fs::exists(status));
  if(!missing&&(error||!fs::is_regular_file(status)||fs::is_symlink(status)))return false;
  bool interrupted=false;
  if(!missing){
    std::ifstream in(path,std::ios::binary|std::ios::ate);
    if(!in)return false;
    const auto end=in.tellg();
    if(end<0)return false;
    if(end>0){
      in.seekg(-1,std::ios::end);char last=0;
      if(!in.get(last))return false;
      interrupted=last!='\n';
    }
  }
  std::ofstream out(path,std::ios::binary|std::ios::app);
  if(!out)return false;
  if(interrupted)out<<" !interrupted\n";
  out.write(records.data(),static_cast<std::streamsize>(records.size()));
  out.flush();return bool(out);
}
inline std::optional<std::string> LoadDevice(const fs::path& path) {
  if(path.empty())return {};
  if(auto old=Read(path);old){if(DeviceId(*old))return old;return {};}
  std::error_code e; if(fs::exists(path,e)||e)return {};
  try {
    std::random_device random;std::string id; id.reserve(32);
    constexpr std::string_view hex="0123456789abcdef";
    for(int i=0;i<16;++i){const unsigned n=random()&255u;id.push_back(hex[n>>4]);id.push_back(hex[n&15]);}
    if(WriteExclusive(path,id))return id;
  } catch(...) {return {};}
  if(auto other=Read(path);other&&DeviceId(*other))return other;
  return {};
}
struct Record {char kind=0;int64_t day=0;};
inline std::optional<Record> Credit(std::string_view line,Rules r) {
  if(line.empty() || (line.front()!='M' && line.front()!='C'))return {};
  std::istringstream row{std::string(line)};
  char event=0;int64_t utc=0,day=0;
  if(!(row>>event>>utc>>day)||utc<=0||day<=0||(event!='M'&&event!='C'))return {};
  row>>std::ws;
  if(!row.eof()){
    unsigned reward=0;std::string extra;
    if(event!='C'||!(row>>reward)||reward<r.first_reward||reward>r.last_reward||row>>extra)return {};
  }
  return Record{event,day};
}
struct Ledger {
  unsigned baseline=0;
  uint64_t matches=0;
  recomp::playtime::Millis playtime_before=0,playtime_after=0;
  std::set<int64_t> before,after;
  bool marker=false;
};
inline unsigned Cap(uint64_t n,Rules rules) {return unsigned(std::min<uint64_t>(rules.cap,n));}
inline std::optional<Ledger> Scan(std::string_view data,uint64_t owner,std::string_view device,Rules rules,bool require_marker) {
  Ledger result;uint64_t prior_matches=0;
  std::istringstream stream{std::string(data)};std::string line;
  while(std::getline(stream,line)){
    // Incomplete records are not committed, even if they parse cleanly.
    if(stream.eof()&&!data.empty()&&data.back()!='\n')break;
    if(line.starts_with("XP2 ")){
      // Exactly one locally issued, owner-bound migration marker.
      if(result.marker || !require_marker)return {};
      std::istringstream row(line);std::string version,id,extra;uint64_t xuid=0,baseline=0;
      if(!(row>>version>>xuid>>id>>baseline)||row>>extra||xuid!=owner||id!=device||
         !DeviceId(id)||baseline!=Cap(prior_matches*kMatchesXp+result.before.size()*kChallengeXp,rules))return {};
      result.baseline=unsigned(baseline);result.marker=true;continue;
    }
    if(!line.empty()&&line.front()=='L'){
      std::istringstream row(line);char kind;int64_t utc=0;uint64_t ms=0;std::string extra;
      if((row>>kind>>utc>>ms)&&kind=='L'&&utc>0&&ms&&ms<=recomp::playtime::save_period&&!(row>>extra)){
        auto& total=result.marker?result.playtime_after:result.playtime_before;
        total=recomp::playtime::Add(total,ms);
      }
    }
    if(auto record=Credit(line,rules);record){
      if(record->kind=='M'){if(result.marker)++result.matches;else ++prior_matches;}
      else if(result.marker)result.after.insert(record->day);else result.before.insert(record->day);
    }
  }
  if(require_marker&&!result.marker)return {};
  if(!require_marker)result.baseline=Cap(prior_matches*kMatchesXp+result.before.size()*kChallengeXp,rules);
  return result;
}
// Existing 1.x journal is copied once and remains untouched. A missing or
// interrupted device file never changes the old source journal.
inline std::optional<fs::path> Prepare(const fs::path& root,uint64_t owner,std::string_view device,Rules rules) {
  if(!owner||!DeviceId(device))return {};
  const auto path=root/"Devices"/std::to_string(owner)/(std::string(device)+".log");
  if(auto old=Read(path);old){
    if(Scan(*old,owner,device,rules,true))return path;
    return {};
  }
  std::error_code e;if(fs::exists(path,e)||e)return {};
  auto legacy=Read(root/(std::to_string(owner)+".log"),true);if(!legacy)return {};
  auto base=Scan(*legacy,owner,device,rules,false);if(!base)return {};
  const std::string marker="\nXP2 "+std::to_string(owner)+" "+std::string(device)+" "+std::to_string(base->baseline)+"\n";
  if(!legacy->empty()&&legacy->back()!='\n')legacy->append(" !interrupted");
  if(legacy->size()+marker.size()>kLimit)return {};
  if(WriteExclusive(path,*legacy+marker))return path;
  if(auto other=Read(path);other&&Scan(*other,owner,device,rules,true))return path;
  return {};
}
struct Merged {
  unsigned xp=0,devices=0;
  recomp::playtime::Millis playtime_ms=0,local_playtime_ms=0;
  bool local_playtime_valid=false;
};
inline recomp::playtime::Millis CombinedLocalTime(recomp::playtime::Millis merged,
     recomp::playtime::Millis local_anchor,recomp::playtime::Millis local_now) {
  const auto delta=local_now>local_anchor?local_now-local_anchor:0;
  return std::max(local_now,recomp::playtime::Add(merged,delta));
}
// Existing 1.x history may have been copied to each device. Count the largest
// known pre-migration total once, then add each unique device's later records.
inline Merged Merge(const fs::path& root,uint64_t owner,Rules rules,std::string_view local_device={}) {
  if(!owner)return {};
  unsigned baseline=0,count=0;uint64_t matches=0,bytes=0;
  recomp::playtime::Millis playtime_baseline=0,playtime_after=0,local_playtime=0;
  bool local_valid=false;
  std::set<int64_t> prior,earned;
  std::error_code e;
  const auto dir=root/"Devices"/std::to_string(owner);
  std::vector<fs::path> paths;
  for(fs::directory_iterator it(dir,e),end;!e&&it!=end;it.increment(e)){
    const auto& p=it->path();if(p.extension()!=".log"||!DeviceId(PathUtf8(p.stem())))continue;
    if(paths.size()>=kMaxDevices)return {};
    paths.push_back(p);
  }
  if(e)return {};
  std::sort(paths.begin(),paths.end());
  for(const auto& p:paths){
    auto data=Read(p);if(!data)continue;
    bytes+=data->size();if(bytes>4*kLimit)return {};
    auto ledger=Scan(*data,owner,PathUtf8(p.stem()),rules,true);if(!ledger)continue;
    ++count;baseline=std::max(baseline,ledger->baseline);
    playtime_baseline=std::max(playtime_baseline,ledger->playtime_before);
    playtime_after=recomp::playtime::Add(playtime_after,ledger->playtime_after);
    if(PathUtf8(p.stem())==local_device){
      local_playtime=recomp::playtime::Add(ledger->playtime_before,ledger->playtime_after);
      local_valid=true;
    }
    matches+=ledger->matches;prior.insert(ledger->before.begin(),ledger->before.end());
    earned.insert(ledger->after.begin(),ledger->after.end());
  }
  for(auto day:prior)earned.erase(day);
  return {Cap(uint64_t(baseline)+matches*kMatchesXp+earned.size()*kChallengeXp,rules),count,
          recomp::playtime::Add(playtime_baseline,playtime_after),local_playtime,local_valid};
}
} // namespace uno::xp_sync

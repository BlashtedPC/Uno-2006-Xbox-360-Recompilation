#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace rexglue_guide::picture_cache {
inline constexpr size_t kMaxPngBytes = 4u * 1024u * 1024u;
#if defined(UNO_ANDROID_PORT)
inline constexpr size_t kImageBudget = 12u * 1024u * 1024u;
inline constexpr size_t kImageCount = 128;
#else
inline constexpr size_t kImageBudget = 48u * 1024u * 1024u;
inline constexpr size_t kImageCount = 384;
#endif
template<class Key> class Budget {
 public:
  Budget(size_t bytes=kImageBudget, size_t count=kImageCount):max_bytes_(bytes),max_count_(count){}
  std::optional<std::string> Get(const Key& key) {
    auto it=entries_.find(key);
    if(it==entries_.end())return {};
    it->second.used=++clock_;
    return it->second.bytes;
  }
  void Put(const Key& key,const std::string& data) {
    if(data.empty()||data.size()>max_bytes_||!max_count_)return;
    if(auto it=entries_.find(key);it!=entries_.end()){
      bytes_-=it->second.bytes.size();entries_.erase(it);
    }
    while(!entries_.empty()&&(data.size()>max_bytes_-bytes_||entries_.size()>=max_count_)){
      auto it=std::min_element(entries_.begin(),entries_.end(),[](const auto& a,const auto& b){
        return a.second.used<b.second.used;
      });
      bytes_-=it->second.bytes.size();entries_.erase(it);
    }
    entries_.emplace(key,Entry{data,++clock_});bytes_+=data.size();
  }
  void Clear(){entries_.clear();bytes_=0;}
  size_t Bytes()const{return bytes_;}
  size_t Size()const{return entries_.size();}
 private:
  struct Entry{std::string bytes;uint64_t used;};
  size_t max_bytes_,max_count_,bytes_=0;
  uint64_t clock_=0;
  std::map<Key,Entry> entries_;
};
inline bool SafeArchiveName(std::string_view title,std::string_view id){
  const auto hex=[](unsigned char c){return (c>='0'&&c<='9')||(c>='A'&&c<='F')||(c>='a'&&c<='f');};
  const auto safe=[](unsigned char c){return (c>='0'&&c<='9')||(c>='A'&&c<='Z')||(c>='a'&&c<='z')||c=='_'||c=='-';};
  return title.size()==8&&std::all_of(title.begin(),title.end(),hex)&&!id.empty()&&id.size()<=128&&std::all_of(id.begin(),id.end(),safe);
}
inline std::string ReadBounded(const std::filesystem::path& path, size_t max_bytes=kMaxPngBytes){
  std::error_code ec;
  if(!std::filesystem::is_regular_file(std::filesystem::symlink_status(path,ec))||ec)return {};
  std::ifstream f(path,std::ios::binary|std::ios::ate);
  if(!f)return {};
  const auto n=f.tellg();
  if(n<=0||n>std::streamoff(max_bytes))return {};
  std::string data(size_t(n),'\0');
  f.seekg(0);
  if(!f.read(data.data(),std::streamsize(data.size())))return {};
  return data;
}
}

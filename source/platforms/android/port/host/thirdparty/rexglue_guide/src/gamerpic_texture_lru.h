#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include <utility>
namespace rexglue_guide::ui {
class GamerpicTextureLru {
 public:
  void Touch(const std::string& key){touched_[key]=frame_;}
  void Erase(const std::string& key){touched_.erase(key);}
  size_t Size()const{return touched_.size();}
  std::vector<std::string> EndFrame(size_t limit){
    std::vector<std::string> dropped;
    if(touched_.size()>limit){
      std::vector<std::pair<uint64_t,std::string>> old;
      old.reserve(touched_.size());
      for(const auto& [k,f]:touched_)if(f!=frame_)old.emplace_back(f,k);
      std::sort(old.begin(),old.end());
      for(const auto& [f,k]:old){
        if(touched_.size()<=limit)break;
        touched_.erase(k);dropped.push_back(k);
      }
    }
    ++frame_;
    return dropped;
  }
 private:
  uint64_t frame_=1;
  std::unordered_map<std::string,uint64_t> touched_;
};
}

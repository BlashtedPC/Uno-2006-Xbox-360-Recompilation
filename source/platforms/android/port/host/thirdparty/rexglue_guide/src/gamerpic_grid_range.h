#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace rexglue_guide::picture_grid {
struct Range{int first=0,last=0;};
inline Range Visible(int count,int columns,float scroll,float visible_rows){
  if(count<=0||columns<=0||!std::isfinite(scroll)||!std::isfinite(visible_rows)||visible_rows<=0)return {};
  const int64_t rows=(int64_t(count)+columns-1)/columns;
  const double top=std::clamp(double(scroll),0.0,double(rows));
  const double end=std::clamp(top+double(visible_rows),top,double(rows));
  return {int(std::min<int64_t>(count,int64_t(std::floor(top))*columns)),
          int(std::min<int64_t>(count,int64_t(std::ceil(end))*columns))};
}
inline bool ValidIndex(int index,int count){return index>=0&&index<count;}
}

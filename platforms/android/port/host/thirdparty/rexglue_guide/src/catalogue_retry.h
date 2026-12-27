#pragma once
#include <algorithm>
namespace rexglue_guide {
class CatalogueRetry {
 public:
  bool Ready(double now)const noexcept{return now>=next_;}
  void Failed(double now)noexcept{
    next_=now+delay_;
    delay_=std::min(30.0,delay_*2.0);
  }
  void Succeeded()noexcept{next_=-100.0;delay_=2.0;}
 private:
  double next_=-100.0,delay_=2.0;
};
}

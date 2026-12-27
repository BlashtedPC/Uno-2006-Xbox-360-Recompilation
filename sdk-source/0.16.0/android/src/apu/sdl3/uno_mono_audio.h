#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
namespace uno::audio015 {
inline void Mono(std::span<float> samples,std::size_t channels) noexcept {
  if(channels<2||channels>8)return;
  const auto complete=samples.size()-samples.size()%channels;
  for(std::size_t i=0;i<complete;i+=channels){
    double sum=0;for(std::size_t n=0;n<channels;++n){const float v=samples[i+n];if(std::isfinite(v))sum+=v;}
    const float sample=float(std::clamp(sum/double(channels),-1.0,1.0));
    std::fill_n(samples.begin()+i,channels,sample);
  }
}
}

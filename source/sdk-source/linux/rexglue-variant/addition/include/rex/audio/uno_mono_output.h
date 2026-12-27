#pragma once
#include <cstddef>

namespace rex::audio::uno {
// In-place safe at two channels. At six channels, input is a separate stereo
// downmix and the center/LFE/surround outputs remain silent.
inline void DuplicateFrontMono(float* output, const float* stereo, size_t samples, size_t stride) {
  for (size_t n=0;n<samples;++n) {
    const float mono=stereo[n*2]*0.5f+stereo[n*2+1]*0.5f;
    output[n*stride]=output[n*stride+1]=mono;
    for(size_t ch=2;ch<stride;++ch) output[n*stride+ch]=0.0f;
  }
}
}

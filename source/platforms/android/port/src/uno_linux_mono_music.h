#pragma once

#include <SDL3/SDL.h>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace uno {
// Fold privately loaded WAV music onto two equal front channels, without
// touching voice playback or microphone capture. Own the SDL data on failure.
inline bool FoldMusicToFrontMono(SDL_AudioSpec& format, Uint8*& data, Uint32& size, size_t max_bytes) {
  const int frame_bytes=SDL_AUDIO_FRAMESIZE(format);
  if (!data || !size || frame_bytes<=0 || format.freq<=0 || size%frame_bytes ||
      size>std::numeric_limits<int>::max() || uint64_t(size/frame_bytes)*2*sizeof(float)>max_bytes) return false;
  if (format.channels==1) return true;  // Native mono is already correctly mixed by SDL.
  const SDL_AudioSpec target{SDL_AUDIO_F32,2,format.freq};
  Uint8* converted=nullptr;
  int bytes=0;
  if (!SDL_ConvertAudioSamples(&format,data,int(size),&target,&converted,&bytes) || !converted ||
      bytes<=0 || bytes%int(2*sizeof(float)) || size_t(bytes)>max_bytes) {
    SDL_free(converted);
    return false;
  }
  auto* samples=reinterpret_cast<float*>(converted);
  for(size_t n=0;n<size_t(bytes)/sizeof(float);n+=2)
    samples[n]=samples[n+1]=samples[n]*0.5f+samples[n+1]*0.5f;
  SDL_free(data);
  format=target;
  data=converted;
  size=Uint32(bytes);
  return true;
}
}

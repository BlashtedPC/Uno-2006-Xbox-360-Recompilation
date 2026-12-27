#pragma once
#include <cstddef>
#include <cstdint>
struct UnoXrEventV1 { uint32_t type; float u,v; uint32_t position; };
extern "C" {
int UnoXrStartV1(int mode,int dwell_ms);
int UnoXrActiveV1();
void UnoXrStopV1();
void UnoXrFrameV1(uint32_t width,uint32_t height,uint32_t bgra,const uint8_t* data,size_t size);
size_t UnoXrInputV1(UnoXrEventV1* events,size_t count);
}

#pragma once
#include <cstdint>
// Local, versioned ABI. No credentials, lobby data, SDK types or C++ allocation cross this edge.
struct UnoDiscordProviderV2 {
    uint32_t size, version;
    void* (*create)(uint64_t application_id);
    void (*pump)(void*);
    void (*publish)(void*,uint32_t scene,uint32_t round);
    void (*clear)(void*);
    bool (*failed)(void*);
    void (*destroy)(void*);
};
using UnoDiscordProviderEntry=const UnoDiscordProviderV2* (*)();

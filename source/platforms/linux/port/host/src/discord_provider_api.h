#pragma once
#include <cstdint>
// Local, versioned ABI. No credentials, lobby data, SDK types or C++ allocation cross this edge.
struct UnoDiscordProviderV3 {
    uint32_t size, version;
    void* (*create)(uint64_t application_id);
    void (*pump)(void*);
    // The two lines are the title's own rich presence text.
    void (*publish)(void*,const char* details,const char* state);
    void (*clear)(void*);
    bool (*failed)(void*);
    void (*destroy)(void*);
};
using UnoDiscordProviderEntry=const UnoDiscordProviderV3* (*)();

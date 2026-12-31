#pragma once
#include <rex/settings_registry.h>
namespace rexglue_guide {
inline bool UnoHideNotifications() {
    auto setting=REX_SETTINGS().Find("uno.streamer_mode");
    // Until the title settings have been registered, do not show other players' pop-ups.
    return !setting || (*setting)->GetText()=="true";
}
}

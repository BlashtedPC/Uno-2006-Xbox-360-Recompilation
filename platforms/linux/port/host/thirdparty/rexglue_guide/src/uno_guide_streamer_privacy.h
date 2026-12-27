#pragma once
#include <rex/settings_registry.h>
namespace rexglue_guide {
inline bool UnoStreamerPrivacyActive() {
    auto setting=REX_SETTINGS().Find("uno.streamer_mode");
    // Until the title settings have been registered, do not display private notifications.
    return !setting || (*setting)->GetText()=="true";
}
}

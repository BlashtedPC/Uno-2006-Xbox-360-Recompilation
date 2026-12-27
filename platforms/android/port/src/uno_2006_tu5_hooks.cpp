// uno_2006_tu5 - ReXGlue Recompiled Project

#include "generated/default/uno_2006_tu5_funcs.h"

#include "uno_fps_counter.h"
// Existing UNO native guest frame-count hook. No simulated frame samples.
void uno_note_guest_frame() {
  uno::guest_frame_count.fetch_add(1, std::memory_order_relaxed);
}

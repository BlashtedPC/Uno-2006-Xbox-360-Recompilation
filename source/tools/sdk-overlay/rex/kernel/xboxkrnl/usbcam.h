#pragma once

namespace rex::kernel::xboxkrnl {

// Titles with an in-game camera preference can keep the host device closed
// until that preference allows capture. Device enumeration remains available.
void SetUsbCamHostCaptureAllowed(bool allowed);

// Enumerates a usable capture device without opening it.
bool IsUsbCamHostDeviceAvailable();

}  // namespace rex::kernel::xboxkrnl

#include "core/streamproof.h"

namespace clarity::core {

bool set_capture_exclusion(HWND window, bool excluded) {
    if (window == nullptr) return false;
    return SetWindowDisplayAffinity(window, excluded ? kExcludeFromCapture : kAffinityNone) !=
           FALSE;
}

}  // namespace clarity::core

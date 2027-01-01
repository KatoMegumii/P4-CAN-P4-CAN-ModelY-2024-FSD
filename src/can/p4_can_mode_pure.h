#pragma once
#include <stdint.h>

// Standard 3-bus 2024 Model Y HW4.0: listen-only only when USB passive logger is enabled.
static inline bool p4CanReceiveOnlyPure(uint8_t physicalBus, bool usbPassive) {
  (void)physicalBus;
  return usbPassive;
}

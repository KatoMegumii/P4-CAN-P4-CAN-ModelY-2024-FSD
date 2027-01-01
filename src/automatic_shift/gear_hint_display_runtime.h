#pragma once
#include "gear_hint_display_pure.h"
#include "gear_hint_v12_raw_pure.h"
#include "gear_hint_v12_live_pure.h"
#include "gear_shift_pure.h"

#define P4CAN_GEAR_HINT_DISPLAY 1
static gearhint::DisplayHintObserver gearHintDisplayObserver;
static gearhint::DisplayHintObserver gearHintPrearmVisionObserver = [] {
  gearhint::DisplayHintObserver observer;
  observer.brakeGated = false;
  return observer;
}();
static portMUX_TYPE gearHintDisplayMux = portMUX_INITIALIZER_UNLOCKED;
static gearhintv12::RawObserver gearHintV12RawObserver;
static gearhintv12live::Observer gearHintV12LiveObserver;
static gearshift::TemplateObserver gearShiftTemplateObserver;

struct BrakeLightObserver {
  uint8_t status = 0; // 0=LIGHT_OFF, 1=LIGHT_ON, 2=LIGHT_FAULT, 3=LIGHT_SNA
  uint32_t observedMs = 0;
  bool seen = false;
  void reset() {
    status = 0;
    observedMs = 0;
    seen = false;
  }
  void observe(uint8_t bus, uint32_t id, uint8_t dlc, const uint8_t *data, uint32_t now) {
    if (bus == 0 && (id == 0x3E2 || id == 0x3E3) && dlc >= 1 && data) {
      status = data[0] & 3;
      observedMs = now;
      seen = true;
    }
  }
};
static BrakeLightObserver gearShiftBrakeLightObserver;

struct CreepPedalTorqueObserver {
  int16_t brakeRodMmX100 = -1;
  uint32_t brakeRodMs = 0;
  bool brakeRodSeen = false;
  int32_t steeringTorqueCentiNm = 0;
  uint32_t steeringTorqueMs = 0;
  bool steeringTorqueSeen = false;
  void reset() {
    brakeRodMmX100 = -1; brakeRodMs = 0; brakeRodSeen = false;
    steeringTorqueCentiNm = 0; steeringTorqueMs = 0; steeringTorqueSeen = false;
  }
  void observe(uint8_t bus, uint32_t id, uint8_t dlc, const uint8_t *data, uint32_t now) {
    if (!data) return;
    if (bus == 1 && id == 0x39Du && dlc >= 5) {
      const uint16_t rawRod = static_cast<uint16_t>(
          ((data[2] >> 5) & 0x07u) |
          (static_cast<uint16_t>(data[3]) << 3) |
          (static_cast<uint16_t>(data[4] & 0x01u) << 11));
      if (rawRod != 4095u) {
        const int32_t mmX100 = (static_cast<int32_t>(rawRod) * 15625) / 10000 - 500;
        brakeRodMmX100 = static_cast<int16_t>(mmX100 < 0 ? 0 : mmX100);
        brakeRodMs = now;
        brakeRodSeen = true;
      }
    } else if (((bus == 2 && id == 0x370u) || (bus == 0 && id == 0x372u)) && dlc >= 4) {
      const uint16_t rawT = static_cast<uint16_t>(((data[2] & 0x0Fu) << 8) | data[3]);
      if (rawT != 4095u) {
        steeringTorqueCentiNm = static_cast<int32_t>(rawT) - 2050;
        steeringTorqueMs = now;
        steeringTorqueSeen = true;
      }
    }
  }
};
static CreepPedalTorqueObserver gearCreepPedalTorqueObserver;

// Physical identities are fixed: BODY=0, CHASSIS=1, PARTY=2. This observer is
// independent of the feature A/B routes. It never modifies a receive buffer.
static inline void gearHintDisplayObserveRaw(uint8_t bus, uint32_t id,
    uint8_t dlc, bool extended, bool remote, const uint8_t *data) {
  const bool legacy = (bus == 1 && (id == 0x118 || id == 0x145)) ||
      (bus == 2 && (id == 0x255 || id == 0x12B));
  const bool v12 = gearhintv12::accepts(bus, id);
  const bool shiftTemplate = bus == 0 && (id == 0x229 || id == 0x678);
  const bool brakeLight = bus == 0 && (id == 0x3E2 || id == 0x3E3);
  const bool creepExtra = (bus == 1 && id == 0x39D) || (bus == 2 && id == 0x370) || (bus == 0 && id == 0x372);
  if (!legacy && !v12 && !shiftTemplate && !brakeLight && !creepExtra) return;
  const uint32_t now = static_cast<uint32_t>(millis());
  portENTER_CRITICAL(&gearHintDisplayMux);
  if (brakeLight) gearShiftBrakeLightObserver.observe(bus, id, dlc, data, now);
  if (creepExtra) gearCreepPedalTorqueObserver.observe(bus, id, dlc, data, now);
  if (legacy) {
    gearHintDisplayObserver.observe(bus, id, dlc, extended, remote, data, now);
    gearHintPrearmVisionObserver.observe(bus, id, dlc, extended, remote, data, now);
  }
  if (v12) gearHintV12RawObserver.observe(bus, id, dlc, extended, remote, data, now);
  if (v12) gearHintV12LiveObserver.observe(bus, id, dlc, extended, remote, data, now);
  if (shiftTemplate) gearShiftTemplateObserver.observe(bus, id, dlc, extended, remote, data, now);
  portEXIT_CRITICAL(&gearHintDisplayMux);
}

static inline void gearHintDisplayInvalidateBus(uint8_t bus) {
  if (bus >= gearhintv12::kBusCount) return;
  portENTER_CRITICAL(&gearHintDisplayMux);
  if (bus == 1 || bus == 2) {
    gearHintDisplayObserver = {};
    gearHintPrearmVisionObserver = {};
    gearHintPrearmVisionObserver.brakeGated = false;
  }
  if (bus == 0) {
    gearShiftTemplateObserver.reset();
    gearShiftBrakeLightObserver.reset();
  }
  gearHintV12RawObserver.reset();
  gearHintV12LiveObserver.reset();
  gearCreepPedalTorqueObserver.reset();
  portEXIT_CRITICAL(&gearHintDisplayMux);
}

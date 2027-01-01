#pragma once
#include <stdint.h>
#include <string.h>
#include "../can/tesla_can_fields_pure.h"

// MPP / Map Speed Limit Override on CHASSIS CAN (2024 Model Y HW4.0 CN):
//
// 1) PRIMARY: CHASSIS 0x2F8 (1 Hz, NO rolling counter, NO checksum — verified live!)
//    Real-car capture:
//      Garage (30 km/h): 00 A9 5D 34 00 E8 06 1F  -> data[6] & 0x1F = 6  (6*5  = 30 km/h)
//      Road   (60 km/h): 06 40 05 04 00 E8 0C 1F  -> data[6] & 0x1F = 12 (12*5 = 60 km/h)
//      data[5] bit6      = UI_mapSpeedLimitUnits (1 = KPH)
//      data[6] bits 4..0 = UI_mppSpeedLimit (5 km/h per LSB, 1..30 -> 5..150 km/h, 0=UNK, 31=SNA)
//      data[6] bit7      = UI_conditionalLimitActive
//      data[7] bits 4..0 = UI_conditionalSpeedLimit (5 km/h per LSB, 31=SNA)
//
// 2) SECONDARY: CHASSIS 0x238 (ID238UI_driverAssistMapData, 2 Hz, counter + checksum)
//    Carries roadClass, controlledAccess, school dependency, countryCode (CN=156, NEVER modified),
//    and legacy UI_mapSpeedLimit (5-bit enum). Strict single follow-frame on CHASSIS ONLY
//    (BODY TX is permanently disabled to prevent BODY bus-off collisions).
//
// 3) MONITOR: CHASSIS 0x399 (ID399DAS_status, 2 Hz)
//    data[1] bits 4..0 = DAS_fusedSpeedLimit (5 km/h per LSB) — live verification feedback!

static constexpr uint16_t MPP_MAP_DATA_ID = 0x238u;
static constexpr uint16_t MPP_GPS_SPEED_ID = 0x2F8u;
static constexpr uint16_t MPP_DAS_STATUS_ID = 0x399u;

static constexpr uint8_t MPP_MODE_OFF = 0u;
static constexpr uint8_t MPP_MODE_TIERED = 1u;  // Smart 4-tier + elevated/tunnel drop-hold + 2.5s glitch debounce
static constexpr uint8_t MPP_MODE_OFFSET = 2u;  // Stock + fixed offset (capped at tier3)
static constexpr uint8_t MPP_MODE_FIXED = 3u;   // Fixed target override

static constexpr uint8_t MPP_TUNNEL_GUARD_OFF = 0u;
static constexpr uint8_t MPP_TUNNEL_GUARD_HOLD_TIER2 = 1u;  // Hold elevated tier (e.g. 100 km/h)
static constexpr uint8_t MPP_TUNNEL_GUARD_SOFT_90 = 2u;     // Gentle step down to 90 km/h (capped by tier2)

static constexpr uint8_t MPP_SPEED_ENUM_UNKNOWN = 0u;
static constexpr uint8_t MPP_SPEED_ENUM_90 = 19u;
static constexpr uint8_t MPP_SPEED_ENUM_UNLIMITED = 30u;
static constexpr uint8_t MPP_SPEED_ENUM_SNA = 31u;

static constexpr uint8_t MPP_DEFAULT_TIER0_ENUM = 13u;   // 60 km/h (stock <= 50)
static constexpr uint8_t MPP_DEFAULT_TIER1_ENUM = 15u;   // 70 km/h (stock 55..70)
static constexpr uint8_t MPP_DEFAULT_TIER2_ENUM = 21u;   // 100 km/h (stock 75..100)
static constexpr uint8_t MPP_DEFAULT_TIER3_ENUM = 25u;   // 120 km/h (stock > 100)
static constexpr uint8_t MPP_DEFAULT_FIXED_ENUM = 25u;   // 120 km/h
static constexpr uint8_t MPP_DEFAULT_OFFSET_KPH = 20u;   // +20 km/h
static constexpr uint8_t MPP_DEFAULT_LOW_GUARD_KPH = 25u; // <=25 km/h passthrough when driving slow

static constexpr uint8_t MPP_ROAD_CLASS_MINOR = 6u;
static constexpr uint8_t MPP_DEP_SCHOOL = 1u;

static constexpr uint16_t MPP_DROP_HOLD_ARM_SPEED_KPH = 65u;
static constexpr uint16_t MPP_DROP_HOLD_RELEASE_SPEED_KPH = 55u;
static constexpr uint32_t MPP_DROP_HOLD_LOW_SPEED_MS = 3000u;

// Anti-glitch protection while cruising on real roads:
static constexpr uint16_t MPP_FAST_BYPASS_GUARD_SPEED_KPH = 35u;  // >=35 km/h ignores transient garage/minor-road glitches
static constexpr uint16_t MPP_DEBOUNCE_MIN_SPEED_KPH = 30u;       // >=30 km/h debounces sudden downward drops
static constexpr uint32_t MPP_DROP_DEBOUNCE_MS = 2500u;           // Lower limit must persist 2.5s before dropping

enum MppEvalReason : uint8_t {
  MPP_REASON_OFF = 0,
  MPP_REASON_NO_STOCK = 1,
  MPP_REASON_WAIT_AP = 2,
  MPP_REASON_LOW_GUARD = 3,
  MPP_REASON_MINOR_ROAD = 4,
  MPP_REASON_SCHOOL_ZONE = 5,
  MPP_REASON_ALREADY_HIGH = 6,
  MPP_REASON_ACTIVE = 7,
  MPP_REASON_TUNNEL_HOLD = 8,
  MPP_REASON_GLITCH_HOLD = 9,
};

struct MppConfigPure {
  uint8_t mode = MPP_MODE_OFF;
  uint8_t tier0Enum = MPP_DEFAULT_TIER0_ENUM;
  uint8_t tier1Enum = MPP_DEFAULT_TIER1_ENUM;
  uint8_t tier2Enum = MPP_DEFAULT_TIER2_ENUM;
  uint8_t tier3Enum = MPP_DEFAULT_TIER3_ENUM;
  uint8_t fixedEnum = MPP_DEFAULT_FIXED_ENUM;
  uint8_t offsetKph = MPP_DEFAULT_OFFSET_KPH;
  uint8_t lowGuardKph = MPP_DEFAULT_LOW_GUARD_KPH;
  uint8_t tunnelGuardMode = MPP_TUNNEL_GUARD_HOLD_TIER2;
  bool minorRoadGuard = true;
  bool onlyDuringAp = false;
  bool dualBus = false;  // Permanently forced false (CHASSIS-only prevents BODY bus-off)
};

struct MppTunnelTrackerPure {
  bool cruiseArmed = false;
  bool dropHoldActive = false;
  uint32_t lowSpeedSinceMs = 0;

  // Anti-glitch downward-drop debounce
  uint8_t heldEffectiveEnum = 0;
  uint32_t dropPendingSinceMs = 0;
};

struct MppEvalResultPure {
  bool shouldOverride = false;
  uint8_t effectiveEnum = MPP_SPEED_ENUM_SNA;
  uint8_t reason = MPP_REASON_OFF;
  bool tunnelActive = false;
};

static inline uint8_t mppModeSanitizePure(uint8_t mode) {
  return mode <= MPP_MODE_FIXED ? mode : MPP_MODE_OFF;
}

static inline uint8_t mppTunnelGuardSanitizePure(uint8_t m) {
  return m <= MPP_TUNNEL_GUARD_SOFT_90 ? m : MPP_TUNNEL_GUARD_HOLD_TIER2;
}

static inline uint8_t mppClampEnumPure(uint8_t e, uint8_t lo, uint8_t hi, uint8_t defVal) {
  return (e >= lo && e <= hi) ? e : defVal;
}

static inline uint8_t mppOffsetSanitizePure(uint8_t kph) {
  if (kph == 10u || kph == 20u || kph == 30u) return kph;
  return MPP_DEFAULT_OFFSET_KPH;
}

static inline uint8_t mppLowGuardSanitizePure(uint8_t kph) {
  if (kph == 0u || kph == 20u || kph == 25u || kph == 30u) return kph;
  return MPP_DEFAULT_LOW_GUARD_KPH;
}

static inline MppConfigPure mppSanitizeConfigPure(MppConfigPure cfg) {
  cfg.mode = mppModeSanitizePure(cfg.mode);
  cfg.tier0Enum = mppClampEnumPure(cfg.tier0Enum, 9u, 17u, MPP_DEFAULT_TIER0_ENUM);
  cfg.tier1Enum = mppClampEnumPure(cfg.tier1Enum, 11u, 21u, MPP_DEFAULT_TIER1_ENUM);
  cfg.tier2Enum = mppClampEnumPure(cfg.tier2Enum, 15u, 25u, MPP_DEFAULT_TIER2_ENUM);
  cfg.tier3Enum = mppClampEnumPure(cfg.tier3Enum, 21u, 30u, MPP_DEFAULT_TIER3_ENUM);
  cfg.fixedEnum = mppClampEnumPure(cfg.fixedEnum, 13u, 30u, MPP_DEFAULT_FIXED_ENUM);
  cfg.offsetKph = mppOffsetSanitizePure(cfg.offsetKph);
  cfg.lowGuardKph = mppLowGuardSanitizePure(cfg.lowGuardKph);
  cfg.tunnelGuardMode = mppTunnelGuardSanitizePure(cfg.tunnelGuardMode);
  cfg.dualBus = false;  // Hard-disabled: BODY 0x238 TX caused BODY Bus-Off; CHASSIS 0x2F8 is authoritative
  return cfg;
}

static inline uint16_t mppSpeedEnumToKphPure(uint8_t e) {
  static constexpr uint16_t kTable[32] = {
      0,   5,   7,   10,  15,  20,  25,  30,
      35,  40,  45,  50,  55,  60,  65,  70,
      75,  80,  85,  90,  95,  100, 105, 110,
      115, 120, 130, 140, 150, 160, 999, 0
  };
  return e < 32u ? kTable[e] : 0u;
}

static inline uint8_t mppKphToEnumCeilPure(uint16_t kph) {
  if (kph == 0u) return MPP_SPEED_ENUM_UNKNOWN;
  if (kph >= 999u) return MPP_SPEED_ENUM_UNLIMITED;
  for (uint8_t e = 1u; e <= 29u; ++e) {
    if (mppSpeedEnumToKphPure(e) >= kph) return e;
  }
  return 29u;
}

static inline uint16_t mppDecode2F8KphPure(const uint8_t data[8]) {
  if (!data) return 0u;
  const uint8_t raw = (uint8_t)(data[6] & 0x1Fu);
  if (raw == 0u || raw == 31u) return 0u;
  return (uint16_t)raw * 5u;
}

static inline uint8_t mppKphTo2F8RawPure(uint16_t kph) {
  if (kph >= 150u) return 30u;
  uint8_t raw = (uint8_t)((kph + 2u) / 5u);
  if (raw < 1u) raw = 1u;
  if (raw > 30u) raw = 30u;
  return raw;
}

static inline void mppApply2F8Pure(uint8_t data[8], uint8_t targetEnum) {
  if (!data) return;
  const uint16_t kph = mppSpeedEnumToKphPure(targetEnum);
  const uint8_t raw = (targetEnum == MPP_SPEED_ENUM_UNLIMITED) ? 30u : mppKphTo2F8RawPure(kph);
  data[6] = (uint8_t)((data[6] & 0x60u) | (raw & 0x1Fu));
  data[7] = (uint8_t)((data[7] & 0xE0u) | 0x1Fu);
}

static inline uint16_t mppDecode399FusedKphPure(const uint8_t data[8]) {
  if (!data) return 0u;
  const uint8_t raw = (uint8_t)(data[1] & 0x1Fu);
  if (raw == 0u || raw == 31u) return 0u;
  return (uint16_t)raw * 5u;
}

static inline uint8_t mppDecodeSpeedEnumPure(const uint8_t data[8]) {
  return data ? (uint8_t)(data[1] & 0x1Fu) : MPP_SPEED_ENUM_SNA;
}

static inline uint16_t mppDecodeCountryCodePure(const uint8_t data[8]) {
  return data ? (uint16_t)((uint16_t)data[2] | ((uint16_t)(data[3] & 0x03u) << 8)) : 0u;
}

static inline uint8_t mppDecodeRoadClassPure(const uint8_t data[8]) {
  return data ? (uint8_t)((data[0] >> 3) & 0x07u) : 0u;
}

static inline uint8_t mppDecodeDependencyPure(const uint8_t data[8]) {
  return data ? (uint8_t)(data[0] & 0x07u) : 0u;
}

static inline bool mppDecodeControlledAccessPure(const uint8_t data[8]) {
  return data ? (((data[4] >> 5) & 0x01u) != 0u) : false;
}

static inline const char *mppReasonStrPure(uint8_t reason) {
  switch (reason) {
    case MPP_REASON_OFF:          return "OFF";
    case MPP_REASON_NO_STOCK:     return "NO_STOCK";
    case MPP_REASON_WAIT_AP:      return "WAIT_AP";
    case MPP_REASON_LOW_GUARD:    return "LOW_GUARD";
    case MPP_REASON_MINOR_ROAD:   return "MINOR_ROAD";
    case MPP_REASON_SCHOOL_ZONE:  return "SCHOOL_ZONE";
    case MPP_REASON_ALREADY_HIGH: return "ALREADY_HIGH";
    case MPP_REASON_ACTIVE:       return "ACTIVE";
    case MPP_REASON_TUNNEL_HOLD:  return "TUNNEL_HOLD";
    case MPP_REASON_GLITCH_HOLD:  return "GLITCH_HOLD";
    default:                      return "OFF";
  }
}

static inline void mppTunnelTrackerResetPure(MppTunnelTrackerPure &trk) {
  trk.cruiseArmed = false;
  trk.dropHoldActive = false;
  trk.lowSpeedSinceMs = 0u;
  trk.heldEffectiveEnum = 0u;
  trk.dropPendingSinceMs = 0u;
}

static inline void mppDropDebounceResetPure(MppTunnelTrackerPure &trk) {
  trk.heldEffectiveEnum = 0u;
  trk.dropPendingSinceMs = 0u;
}

static inline bool mppTunnelTrackerStepPure(MppTunnelTrackerPure &trk,
                                            uint8_t tunnelGuardMode,
                                            bool stockValid,
                                            uint16_t stockKph,
                                            bool controlledAccess,
                                            bool vehSpeedValid,
                                            uint16_t vehSpeedKph,
                                            uint32_t nowMs) {
  if (!stockValid || tunnelGuardMode == MPP_TUNNEL_GUARD_OFF || stockKph == 0u) {
    trk.cruiseArmed = false;
    trk.dropHoldActive = false;
    trk.lowSpeedSinceMs = 0u;
    return false;
  }
  if (stockKph >= 75u) {
    trk.cruiseArmed = true;
    trk.dropHoldActive = false;
    trk.lowSpeedSinceMs = 0u;
    return false;
  }
  if (stockKph <= 50u) {
    trk.cruiseArmed = false;
    trk.dropHoldActive = false;
    trk.lowSpeedSinceMs = 0u;
    return false;
  }
  if (controlledAccess) {
    trk.cruiseArmed = true;
    trk.dropHoldActive = true;
    trk.lowSpeedSinceMs = 0u;
    return true;
  }
  if (!trk.dropHoldActive) {
    if (trk.cruiseArmed && vehSpeedValid && vehSpeedKph >= MPP_DROP_HOLD_ARM_SPEED_KPH) {
      trk.dropHoldActive = true;
      trk.lowSpeedSinceMs = 0u;
    } else if (vehSpeedValid && vehSpeedKph < MPP_DROP_HOLD_RELEASE_SPEED_KPH) {
      trk.cruiseArmed = false;
    }
  } else {
    if (vehSpeedValid && vehSpeedKph < MPP_DROP_HOLD_RELEASE_SPEED_KPH) {
      const uint32_t stamp = nowMs ? nowMs : 1u;
      if (trk.lowSpeedSinceMs == 0u) {
        trk.lowSpeedSinceMs = stamp;
      } else if ((uint32_t)(stamp - trk.lowSpeedSinceMs) >= MPP_DROP_HOLD_LOW_SPEED_MS) {
        trk.cruiseArmed = false;
        trk.dropHoldActive = false;
        trk.lowSpeedSinceMs = 0u;
      }
    } else {
      trk.lowSpeedSinceMs = 0u;
    }
  }
  return trk.dropHoldActive;
}

static inline uint8_t mppTunnelTargetEnumPure(const MppConfigPure &cfg) {
  if (cfg.tunnelGuardMode == MPP_TUNNEL_GUARD_SOFT_90) {
    return cfg.tier2Enum < MPP_SPEED_ENUM_90 ? cfg.tier2Enum : MPP_SPEED_ENUM_90;
  }
  return cfg.tier2Enum;
}

static inline MppEvalResultPure mppEvaluatePure(const MppConfigPure &rawCfg,
                                                MppTunnelTrackerPure &trk,
                                                bool stockValid,
                                                uint8_t stockEnum,
                                                uint8_t roadClass,
                                                uint8_t dep,
                                                bool controlledAccess,
                                                bool vehSpeedValid,
                                                uint16_t vehSpeedKph,
                                                bool apActive,
                                                uint32_t nowMs) {
  const MppConfigPure cfg = mppSanitizeConfigPure(rawCfg);
  MppEvalResultPure out;
  out.effectiveEnum = stockEnum;

  if (cfg.mode == MPP_MODE_OFF) {
    mppTunnelTrackerResetPure(trk);
    out.reason = MPP_REASON_OFF;
    return out;
  }
  if (!stockValid) {
    mppTunnelTrackerResetPure(trk);
    out.reason = MPP_REASON_NO_STOCK;
    return out;
  }

  const bool validNumStock = (stockEnum != MPP_SPEED_ENUM_UNKNOWN &&
                              stockEnum != MPP_SPEED_ENUM_SNA &&
                              stockEnum != MPP_SPEED_ENUM_UNLIMITED);
  const uint16_t stockKph = validNumStock ? mppSpeedEnumToKphPure(stockEnum) : 0u;

  const bool tunnelHold = (cfg.mode == MPP_MODE_TIERED || cfg.mode == MPP_MODE_OFFSET) &&
                          validNumStock &&
                          mppTunnelTrackerStepPure(trk, cfg.tunnelGuardMode, true, stockKph,
                                                   controlledAccess, vehSpeedValid, vehSpeedKph, nowMs);

  if (cfg.onlyDuringAp && !apActive) {
    mppDropDebounceResetPure(trk);
    out.reason = MPP_REASON_WAIT_AP;
    return out;
  }

  if (cfg.mode == MPP_MODE_FIXED) {
    mppDropDebounceResetPure(trk);
    out.effectiveEnum = cfg.fixedEnum;
    if (stockEnum == cfg.fixedEnum) {
      out.reason = MPP_REASON_ALREADY_HIGH;
      return out;
    }
    out.shouldOverride = true;
    out.reason = MPP_REASON_ACTIVE;
    return out;
  }

  if (stockEnum == MPP_SPEED_ENUM_UNKNOWN || stockEnum == MPP_SPEED_ENUM_SNA) {
    // Brief UNKNOWN/SNA frame while cruising: hold previous valid target for 2.5s before giving up
    if (trk.heldEffectiveEnum != 0u && vehSpeedValid && vehSpeedKph >= MPP_DEBOUNCE_MIN_SPEED_KPH) {
      const uint32_t stamp = nowMs ? nowMs : 1u;
      if (trk.dropPendingSinceMs == 0u) trk.dropPendingSinceMs = stamp;
      if ((uint32_t)(stamp - trk.dropPendingSinceMs) < MPP_DROP_DEBOUNCE_MS) {
        out.shouldOverride = true;
        out.effectiveEnum = trk.heldEffectiveEnum;
        out.reason = MPP_REASON_GLITCH_HOLD;
        return out;
      }
    }
    mppDropDebounceResetPure(trk);
    out.reason = MPP_REASON_NO_STOCK;
    return out;
  }
  if (stockEnum == MPP_SPEED_ENUM_UNLIMITED) {
    mppDropDebounceResetPure(trk);
    out.reason = MPP_REASON_ALREADY_HIGH;
    return out;
  }

  // Speed-aware garage/minor-road guards: ignore transient <=25 or Class-6 map glitches while cruising >=35 km/h
  const bool movingFast = vehSpeedValid && vehSpeedKph >= MPP_FAST_BYPASS_GUARD_SPEED_KPH;
  if (cfg.lowGuardKph > 0u && stockKph <= cfg.lowGuardKph && !movingFast) {
    mppDropDebounceResetPure(trk);
    out.reason = MPP_REASON_LOW_GUARD;
    return out;
  }
  if (cfg.minorRoadGuard) {
    if (dep == MPP_DEP_SCHOOL) {
      mppDropDebounceResetPure(trk);
      out.reason = MPP_REASON_SCHOOL_ZONE;
      return out;
    }
    if (roadClass == MPP_ROAD_CLASS_MINOR && !movingFast) {
      mppDropDebounceResetPure(trk);
      out.reason = MPP_REASON_MINOR_ROAD;
      return out;
    }
  }

  uint8_t desiredEnum = stockEnum;
  if (cfg.mode == MPP_MODE_TIERED) {
    if (stockKph <= 50u) {
      desiredEnum = cfg.tier0Enum;
    } else if (stockKph <= 70u) {
      desiredEnum = cfg.tier1Enum;
    } else if (stockKph <= 100u) {
      desiredEnum = cfg.tier2Enum;
    } else {
      desiredEnum = cfg.tier3Enum;
    }
  } else if (cfg.mode == MPP_MODE_OFFSET) {
    const uint16_t bumpedKph = (uint16_t)(stockKph + cfg.offsetKph);
    desiredEnum = mppKphToEnumCeilPure(bumpedKph);
    if (cfg.tier3Enum < MPP_SPEED_ENUM_UNLIMITED && desiredEnum > cfg.tier3Enum) {
      desiredEnum = cfg.tier3Enum;
    }
  }

  bool usedTunnelGuard = false;
  if (tunnelHold) {
    const uint8_t guardEnum = mppTunnelTargetEnumPure(cfg);
    if (guardEnum > desiredEnum) {
      desiredEnum = guardEnum;
      usedTunnelGuard = true;
    }
  }

  // Never lower a higher stock speed limit
  if (desiredEnum < stockEnum) {
    desiredEnum = stockEnum;
  }

  // 2.5s downward-drop glitch filter while cruising >= 30 km/h
  bool usedGlitchHold = false;
  if (trk.heldEffectiveEnum == 0u || desiredEnum >= trk.heldEffectiveEnum) {
    trk.heldEffectiveEnum = desiredEnum;
    trk.dropPendingSinceMs = 0u;
  } else {
    if (vehSpeedValid && vehSpeedKph >= MPP_DEBOUNCE_MIN_SPEED_KPH) {
      const uint32_t stamp = nowMs ? nowMs : 1u;
      if (trk.dropPendingSinceMs == 0u) {
        trk.dropPendingSinceMs = stamp;
      }
      if ((uint32_t)(stamp - trk.dropPendingSinceMs) < MPP_DROP_DEBOUNCE_MS) {
        desiredEnum = trk.heldEffectiveEnum;
        usedGlitchHold = true;
      } else {
        trk.heldEffectiveEnum = desiredEnum;
        trk.dropPendingSinceMs = 0u;
      }
    } else {
      trk.heldEffectiveEnum = desiredEnum;
      trk.dropPendingSinceMs = 0u;
    }
  }

  if (desiredEnum <= stockEnum) {
    out.effectiveEnum = stockEnum;
    out.reason = MPP_REASON_ALREADY_HIGH;
    return out;
  }

  out.shouldOverride = true;
  out.effectiveEnum = desiredEnum;
  out.tunnelActive = usedTunnelGuard;
  out.reason = usedTunnelGuard ? MPP_REASON_TUNNEL_HOLD
                               : (usedGlitchHold ? MPP_REASON_GLITCH_HOLD : MPP_REASON_ACTIVE);
  return out;
}

static inline void mppApply238Pure(uint8_t data[8], uint8_t targetEnum, uint8_t nextCounter) {
  if (!data) return;
  const uint8_t safeEnum = mppClampEnumPure(targetEnum, 1u, 30u, MPP_DEFAULT_FIXED_ENUM);
  data[1] = (uint8_t)((data[1] & 0xE0u) | (safeEnum & 0x1Fu));
  data[6] = (uint8_t)((data[6] & 0x0Fu) | ((nextCounter & 0x0Fu) << 4));
  data[7] = teslaAdditiveChecksumPure(MPP_MAP_DATA_ID, data);
}

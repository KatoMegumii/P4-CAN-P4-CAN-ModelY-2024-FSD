// ─────────────────────────────────────────────────────────────
// 电池状态（BMS 只读解析）—— 首页电池卡与 /api/feifan/gauge 数据源
//
// 报文定义来自公开发布的 Tesla Model 3/Y DBC：
//   joshwardell/model3dbc  →  Model3CAN.dbc
//
//   0x292 (658) ID292BMS_SOC   8 bytes
//       SOCave292 30|10@1+  0.1  %
//   0x33A (826) ID33AUI_rangeSOC
//       UI_Range      0|10@1+  1  mi  (换算 km)
//       UI_SOC       48|7 @1+  1  %
//   0x132 (306) ID132HVBattAmpVolt
//       BattVoltage132        0|16@1+  0.01  V
//       SmoothBattCurrent132 16|16@1- -0.1   A
//       ChargeHoursRemaining 48|12@1+  1    min
//   0x332 (818) ID332BattBrickMinMax (Mux 1 电芯电压最值)
//       BattBrickVoltageMax332 m1  2|12@1+ 0.002 V
//       BattBrickVoltageMin332 m1 16|12@1+ 0.002 V
//   0x3B6 (950) ID3B6odometer
//       Odometer3B6 0|32@1+ 0.001 km (即米)
//
// 安全边界：本模块**只读**。不写任何 BMS 帧，不改 TX 闸门，不参与注入决策。
// ─────────────────────────────────────────────────────────────
#pragma once
#include <stdint.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"

#define FF_BATT_ID_SOC    0x292u
#define FF_BATT_ID_RANGE  0x33Au
#define FF_BATT_ID_HV     0x132u
#define FF_BATT_ID_BRICK  0x332u
#define FF_BATT_ID_ODO    0x3B6u

struct FeifanBatterySnapshot {
  bool     socValid;
  bool     rangeValid;
  bool     hvValid;
  bool     cellValid;
  bool     odoValid;
  uint16_t socTenths;      // 0.1 %
  uint16_t rangeKm;        // km
  uint16_t uiSocPct;       // 0x33A UI_SOC
  uint16_t packVoltsX100;  // 0.01 V
  int16_t  packCurrAx10;   // 0.1 A (signed)
  int16_t  packPowerKwX10; // 0.1 kW (signed)
  uint16_t chgMinRem;      // 0..4094 min, 0xFFFF = NA
  uint16_t cellMaxMv;      // mV
  uint16_t cellMinMv;      // mV
  uint32_t odometerKmX10;  // 0.1 km
  uint8_t  socBus;
  uint8_t  rangeBus;
  uint32_t lastSocMs;
  uint32_t lastRangeMs;
  uint32_t lastHvMs;
  uint32_t lastCellMs;
  uint32_t lastOdoMs;
  uint8_t  odoBus;
  uint32_t odoRejected;
  uint32_t socFrames;
  uint32_t rangeFrames;
  uint8_t  last292[8];
  uint8_t  last33A[8];
};

static volatile bool     ffBattSocValid = false;
static volatile bool     ffBattRangeValid = false;
static volatile bool     ffBattHvValid = false;
static volatile bool     ffBattCellValid = false;
static volatile bool     ffBattOdoValid = false;
static volatile uint16_t ffBattSocTenths = 0;
static volatile uint16_t ffBattRangeKm = 0;
static volatile uint16_t ffBattUiSoc = 0;
static volatile uint16_t ffBattVoltsX100 = 0;
static volatile int16_t  ffBattCurrAx10 = 0;
static volatile int16_t  ffBattPowerKwX10 = 0;
static volatile uint16_t ffBattChgMinRem = 0xFFFFu;
static volatile uint16_t ffBattCellMaxMv = 0;
static volatile uint16_t ffBattCellMinMv = 0;
static volatile uint32_t ffBattOdoKmX10 = 0;
static volatile uint8_t  ffBattOdoBus = 0xFF;
static volatile uint32_t ffBattOdoRejected = 0;
static volatile uint32_t ffBattOdoRejRaw = 0;
static volatile uint32_t ffBattOdoRejRun = 0;
static volatile uint8_t  ffBattSocBus = 0xFF;
static volatile uint8_t  ffBattRangeBus = 0xFF;
static volatile uint32_t ffBattLastSocMs = 0;
static volatile uint32_t ffBattLastRangeMs = 0;
static volatile uint32_t ffBattLastHvMs = 0;
static volatile uint32_t ffBattLastCellMs = 0;
static volatile uint32_t ffBattLastOdoMs = 0;
static volatile uint32_t ffBattSocFrames = 0;
static volatile uint32_t ffBattRangeFrames = 0;
static volatile uint8_t  ffBattLast292[8] = {0};
static volatile uint8_t  ffBattLast33A[8] = {0};
static portMUX_TYPE ffBattMux = portMUX_INITIALIZER_UNLOCKED;

static inline uint32_t ffBattBitsLE(const uint8_t *data, uint16_t startBit, uint8_t len) {
  uint32_t value = 0;
  for (uint8_t i = 0; i < len; ++i) {
    const uint16_t bit = (uint16_t)(startBit + i);
    if (data[bit >> 3] & (uint8_t)(1u << (bit & 7u))) value |= (1u << i);
  }
  return value;
}

static inline void feifanBatteryObserve(uint8_t bus, uint16_t id, uint8_t dlc,
                                        const uint8_t *data, uint32_t nowMs) {
  if (data == nullptr || dlc < 4u) return;

  if (id == FF_BATT_ID_ODO) {
    // DBC: BO_ 950 ID3B6odometer is 4 bytes. Same-ID longer frames on other
    // buses carry different payloads; never read them as an odometer.
    if (dlc != 4u) return;
    const uint32_t rawM = ffBattBitsLE(data, 0, 32);
    // DBC VAL_ 950 Odometer3B6 4294967 "SNA"; all-ones is invalid too.
    // 2e9 m = 2 million km, far above any real cluster.
    if (rawM == 0u || rawM == 4294967u || rawM == 0xFFFFFFFFu ||
        rawM > 2000000000UL) {
      portENTER_CRITICAL(&ffBattMux);
      ++ffBattOdoRejected;
      portEXIT_CRITICAL(&ffBattMux);
      return;
    }
    const uint32_t kmX10 = rawM / 100u;
    portENTER_CRITICAL(&ffBattMux);
    bool accept = true;
    if (ffBattOdoValid) {
      const uint32_t old = ffBattOdoKmX10;
      const uint32_t diff = kmX10 > old ? kmX10 - old : old - kmX10;
      // The odometer is monotonic and slow: >1 km between frames is impossible
      // while driving. Reject spikes instead of flashing them on the home card.
      if (diff > 10u) {
        accept = false;
        ++ffBattOdoRejected;
        if (rawM == ffBattOdoRejRaw) ++ffBattOdoRejRun;
        else { ffBattOdoRejRaw = rawM; ffBattOdoRejRun = 1u; }
        // A genuinely rebased cluster (replacement/reset) repeats the same new
        // value; after 50 consecutive identical rejects, lock onto it.
        if (ffBattOdoRejRun >= 50u) { accept = true; ffBattOdoRejRun = 0u; }
      } else {
        ffBattOdoRejRun = 0u;
      }
    }
    if (accept) {
      ffBattOdoKmX10 = kmX10;
      ffBattOdoValid = true;
      ffBattOdoBus = bus;
      ffBattLastOdoMs = nowMs ? nowMs : 1u;
    }
    portEXIT_CRITICAL(&ffBattMux);
    return;
  }

  if (id == FF_BATT_ID_BRICK && dlc >= 4u) {
    if ((data[0] & 0x03u) == 1u) {
      const uint16_t vMax = (uint16_t)(ffBattBitsLE(data, 2, 12) * 2u);
      const uint16_t vMin = (uint16_t)(ffBattBitsLE(data, 16, 12) * 2u);
      if (vMin >= 1000u && vMax >= vMin && vMax <= 5000u) {
        portENTER_CRITICAL(&ffBattMux);
        ffBattCellMaxMv = vMax;
        ffBattCellMinMv = vMin;
        ffBattCellValid = true;
        ffBattLastCellMs = nowMs ? nowMs : 1u;
        portEXIT_CRITICAL(&ffBattMux);
      }
    }
    return;
  }

  if (dlc < 8u) return;

  if (id == FF_BATT_ID_HV) {
    const uint16_t vX100 = (uint16_t)ffBattBitsLE(data, 0, 16);
    const int16_t rawCurr = (int16_t)(uint16_t)ffBattBitsLE(data, 16, 16);
    const int32_t currAx10 = -(int32_t)rawCurr; // DBC (-0.1, 0)
    const uint16_t chgMin = (uint16_t)ffBattBitsLE(data, 48, 12);
    if (vX100 > 5000u && vX100 < 65000u && currAx10 >= -25000 && currAx10 <= 25000) {
      const int32_t kwX10 = ((int32_t)vX100 * currAx10) / 10000;
      portENTER_CRITICAL(&ffBattMux);
      ffBattVoltsX100 = vX100;
      ffBattCurrAx10 = (int16_t)currAx10;
      ffBattPowerKwX10 = (int16_t)kwX10;
      ffBattChgMinRem = (chgMin < 4095u) ? chgMin : 0xFFFFu;
      ffBattHvValid = true;
      ffBattLastHvMs = nowMs ? nowMs : 1u;
      portEXIT_CRITICAL(&ffBattMux);
    }
    return;
  }

  if (id == FF_BATT_ID_SOC) {
    const uint16_t raw = (uint16_t)ffBattBitsLE(data, 30, 10);
    uint8_t copy[8];
    memcpy(copy, data, 8);
    portENTER_CRITICAL(&ffBattMux);
    memcpy((void *)ffBattLast292, copy, 8);
    if (raw > 0u && raw <= 1023u) {
      ffBattSocTenths = raw;
      ffBattSocValid = true;
      ffBattSocBus = bus;
      ffBattLastSocMs = nowMs;
      ++ffBattSocFrames;
    }
    portEXIT_CRITICAL(&ffBattMux);
    return;
  }

  if (id == FF_BATT_ID_RANGE) {
    const uint16_t rangeMi = (uint16_t)ffBattBitsLE(data, 0, 10);
    const uint16_t uiSoc = (uint16_t)ffBattBitsLE(data, 48, 7);
    uint8_t copy[8];
    memcpy(copy, data, 8);
    portENTER_CRITICAL(&ffBattMux);
    memcpy((void *)ffBattLast33A, copy, 8);
    ffBattUiSoc = uiSoc;
    if (rangeMi > 0u && rangeMi <= 1023u) {
      ffBattRangeKm = (uint16_t)(((uint32_t)rangeMi * 1609u + 500u) / 1000u);
      ffBattRangeValid = true;
      ffBattRangeBus = bus;
      ffBattLastRangeMs = nowMs;
      ++ffBattRangeFrames;
    }
    if (!ffBattSocValid && uiSoc > 0u && uiSoc <= 100u) {
      ffBattSocTenths = (uint16_t)(uiSoc * 10u);
      ffBattSocValid = true;
      ffBattSocBus = bus;
      ffBattLastSocMs = nowMs;
    }
    portEXIT_CRITICAL(&ffBattMux);
    return;
  }
}

static inline FeifanBatterySnapshot feifanBatterySnapshot() {
  FeifanBatterySnapshot s = {};
  portENTER_CRITICAL(&ffBattMux);
  s.socValid = ffBattSocValid;
  s.rangeValid = ffBattRangeValid;
  s.hvValid = ffBattHvValid;
  s.cellValid = ffBattCellValid;
  s.odoValid = ffBattOdoValid;
  s.socTenths = ffBattSocTenths;
  s.rangeKm = ffBattRangeKm;
  s.uiSocPct = ffBattUiSoc;
  s.packVoltsX100 = ffBattVoltsX100;
  s.packCurrAx10 = ffBattCurrAx10;
  s.packPowerKwX10 = ffBattPowerKwX10;
  s.chgMinRem = ffBattChgMinRem;
  s.cellMaxMv = ffBattCellMaxMv;
  s.cellMinMv = ffBattCellMinMv;
  s.odometerKmX10 = ffBattOdoKmX10;
  s.socBus = ffBattSocBus;
  s.rangeBus = ffBattRangeBus;
  s.lastSocMs = ffBattLastSocMs;
  s.lastRangeMs = ffBattLastRangeMs;
  s.lastHvMs = ffBattLastHvMs;
  s.lastCellMs = ffBattLastCellMs;
  s.lastOdoMs = ffBattLastOdoMs;
  s.odoBus = ffBattOdoBus;
  s.odoRejected = ffBattOdoRejected;
  s.socFrames = ffBattSocFrames;
  s.rangeFrames = ffBattRangeFrames;
  memcpy(s.last292, (const void *)ffBattLast292, 8);
  memcpy(s.last33A, (const void *)ffBattLast33A, 8);
  portEXIT_CRITICAL(&ffBattMux);
  return s;
}

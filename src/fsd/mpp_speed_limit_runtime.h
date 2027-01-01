#pragma once
#include <Preferences.h>
#include <string.h>
#include "mpp_speed_limit_pure.h"
#include "../core/json_writer_arduino.h"

// Runtime for MPP / Map Speed Limit Override (CHASSIS-ONLY: 0x2F8 PRIMARY + 0x238 SECONDARY).
// - 0x2F8 (UI_mppSpeedLimit, 1 Hz, no counter/checksum):
//     * 0 ms instant follow directly from CHASSIS RX task (<0.2 ms latency, zero stock leak!)
//     * 100 ms periodic keepalive from lightingTask
// - 0x238 (UI_mapSpeedLimit, 2 Hz, counter+checksum):
//     * Strict single 0 ms follow-frame on CHASSIS ONLY (cnt+1, preserves countryCode CN=156)
//     * BODY TX permanently disabled to prevent BODY Bus-Off!
// - 0x399 (DAS_fusedSpeedLimit): passive observer for live confirmation on UI.
// All TX routes through p4CanSendFrame() so Master Kill remains the hard gate.

static constexpr uint32_t MPP_2F8_KEEPALIVE_MS = 100u;

struct MppSpeedLimitRuntime {
  uint32_t epoch = 0;

  // 0x238 (road context + legacy map speed limit)
  bool stock238Valid = false;
  uint8_t stock238Data[8] = {};
  uint8_t stock238Counter = 0;
  uint8_t stock238Enum = MPP_SPEED_ENUM_SNA;
  uint16_t stockCountry = 0;
  uint8_t stockRoadClass = 0;
  uint8_t stockDep = 0;
  bool stockControlledAccess = false;
  uint32_t stock238Ms = 0;
  uint32_t stock238RxCount = 0;
  bool follow238Pending = false;
  bool sent238 = false;
  uint8_t lastTx238Data[8] = {};
  uint32_t lastTx238Ms = 0;
  uint32_t tx238Ok = 0;
  uint32_t tx238Fail = 0;

  // 0x2F8 (PRIMARY UI_mppSpeedLimit on 2024 Model Y HW4.0)
  bool stock2f8Valid = false;
  uint8_t stock2f8Data[8] = {};
  uint16_t stock2f8Kph = 0;
  uint32_t stock2f8Ms = 0;
  uint32_t stock2f8RxCount = 0;
  bool follow2f8Pending = false;
  bool sent2f8 = false;
  uint8_t lastTx2f8Data[8] = {};
  uint32_t lastTx2f8Ms = 0;
  uint32_t tx2f8Ok = 0;
  uint32_t tx2f8Fail = 0;

  // 0x399 (DAS_fusedSpeedLimit live telemetry)
  bool dasFusedValid = false;
  uint16_t dasFusedKph = 0;
  uint32_t dasFusedMs = 0;

  MppTunnelTrackerPure tunnel;
  bool vehSpeedValid = false;
  uint16_t vehSpeedKph = 0;

  bool active = false;
  bool tunnelActive = false;
  uint8_t stockEnumUsed = MPP_SPEED_ENUM_SNA;
  uint8_t effectiveEnum = MPP_SPEED_ENUM_SNA;
  uint8_t lastReason = MPP_REASON_OFF;
};

static portMUX_TYPE mppSpeedMux = portMUX_INITIALIZER_UNLOCKED;
static MppSpeedLimitRuntime mppState;
static MppConfigPure mppCfg;

static void mppSpeedLimitService();

static void mppSpeedLimitLoad() {
  Preferences p;
  uint32_t w0 = 0, w1 = 0;
  if (p.begin("features", true)) {
    w0 = p.getUInt("mpp_v3a", 0);
    w1 = p.getUInt("mpp_v3b", 0);
    p.end();
  }
  if ((w0 & 0x80000000u) != 0u) {
    MppConfigPure loaded;
    loaded.mode = (uint8_t)(w0 & 0x03u);
    loaded.onlyDuringAp = (w0 & 0x04u) != 0u;
    loaded.dualBus = false;  // Forced CHASSIS-only
    loaded.minorRoadGuard = (w0 & 0x10u) != 0u;
    loaded.tunnelGuardMode = (uint8_t)((w0 >> 5) & 0x03u);
    loaded.tier1Enum = (uint8_t)((w0 >> 8) & 0x1Fu);
    loaded.tier2Enum = (uint8_t)((w0 >> 16) & 0x1Fu);
    loaded.tier3Enum = (uint8_t)((w0 >> 24) & 0x1Fu);
    loaded.fixedEnum = (uint8_t)(w1 & 0x1Fu);
    loaded.offsetKph = (uint8_t)((w1 >> 8) & 0xFFu);
    loaded.lowGuardKph = (uint8_t)((w1 >> 16) & 0xFFu);
    loaded.tier0Enum = (uint8_t)((w1 >> 24) & 0x1Fu);
    loaded = mppSanitizeConfigPure(loaded);
    portENTER_CRITICAL(&mppSpeedMux);
    mppCfg = loaded;
    portEXIT_CRITICAL(&mppSpeedMux);
  }
}

static bool mppSpeedLimitSave(MppConfigPure cfg) {
  cfg = mppSanitizeConfigPure(cfg);
  const uint32_t w0 = 0x80000000u |
                      (uint32_t)(cfg.mode & 0x03u) |
                      (cfg.onlyDuringAp ? 0x04u : 0u) |
                      (cfg.minorRoadGuard ? 0x10u : 0u) |
                      ((uint32_t)(cfg.tunnelGuardMode & 0x03u) << 5) |
                      ((uint32_t)(cfg.tier1Enum & 0x1Fu) << 8) |
                      ((uint32_t)(cfg.tier2Enum & 0x1Fu) << 16) |
                      ((uint32_t)(cfg.tier3Enum & 0x1Fu) << 24);
  const uint32_t w1 = (uint32_t)(cfg.fixedEnum & 0x1Fu) |
                      ((uint32_t)(cfg.offsetKph & 0xFFu) << 8) |
                      ((uint32_t)(cfg.lowGuardKph & 0xFFu) << 16) |
                      ((uint32_t)(cfg.tier0Enum & 0x1Fu) << 24);
  Preferences p;
  bool saved = false;
  if (p.begin("features", false)) {
    const bool okA = (p.putUInt("mpp_v3a", w0) == sizeof(uint32_t)) &&
                     (p.getUInt("mpp_v3a", 0) == w0);
    const bool okB = (p.putUInt("mpp_v3b", w1) == sizeof(uint32_t)) &&
                     (p.getUInt("mpp_v3b", 0) == w1);
    saved = okA && okB;
    p.end();
  }
  if (saved) {
    portENTER_CRITICAL(&mppSpeedMux);
    mppCfg = cfg;
    if (cfg.mode == MPP_MODE_OFF) {
      mppState.active = false;
      mppState.tunnelActive = false;
      mppState.lastReason = MPP_REASON_OFF;
      mppState.follow238Pending = false;
      mppState.follow2f8Pending = false;
      mppTunnelTrackerResetPure(mppState.tunnel);
    } else if (cfg.tunnelGuardMode == MPP_TUNNEL_GUARD_OFF) {
      mppState.tunnel.cruiseArmed = false;
      mppState.tunnel.dropHoldActive = false;
      mppState.tunnel.lowSpeedSinceMs = 0u;
    }
    portEXIT_CRITICAL(&mppSpeedMux);
  }
  return saved;
}

static void mppSpeedLimitObserve(uint8_t bus, uint32_t id, uint8_t dlc,
                                 const uint8_t *data, uint32_t epoch, uint32_t ms) {
  if (bus != P4_CHASSIS || dlc != 8u || !data || epoch == 0u) return;
  if (id != MPP_MAP_DATA_ID && id != MPP_GPS_SPEED_ID && id != MPP_DAS_STATUS_ID) return;

  const uint32_t stamp = ms ? ms : 1u;

  if (id == MPP_DAS_STATUS_ID) {
    const uint16_t fused = mppDecode399FusedKphPure(data);
    portENTER_CRITICAL(&mppSpeedMux);
    if (mppState.epoch != epoch) {
      mppState = MppSpeedLimitRuntime{};
      mppState.epoch = epoch;
    }
    mppState.dasFusedValid = (fused > 0u);
    mppState.dasFusedKph = fused;
    mppState.dasFusedMs = stamp;
    portEXIT_CRITICAL(&mppSpeedMux);
    return;
  }

  bool triggerFastFollow = false;

  if (id == MPP_GPS_SPEED_ID) {
    portENTER_CRITICAL(&mppSpeedMux);
    if (mppState.epoch != epoch) {
      mppState = MppSpeedLimitRuntime{};
      mppState.epoch = epoch;
    }
    auto &s = mppState;
    const bool echo = s.sent2f8 && (uint32_t)(stamp - s.lastTx2f8Ms) <= 220u &&
                      memcmp(data, s.lastTx2f8Data, 8u) == 0;
    if (!echo) {
      s.stock2f8Valid = true;
      memcpy(s.stock2f8Data, data, 8u);
      s.stock2f8Kph = mppDecode2F8KphPure(data);
      s.stock2f8Ms = stamp;
      s.stock2f8RxCount++;
      s.follow2f8Pending = true;
      triggerFastFollow = (mppCfg.mode != MPP_MODE_OFF);
    }
    portEXIT_CRITICAL(&mppSpeedMux);
    if (triggerFastFollow) mppSpeedLimitService();
    return;
  }

  // id == MPP_MAP_DATA_ID (0x238)
  if (data[7] != teslaAdditiveChecksumPure(MPP_MAP_DATA_ID, data)) return;
  portENTER_CRITICAL(&mppSpeedMux);
  if (mppState.epoch != epoch) {
    mppState = MppSpeedLimitRuntime{};
    mppState.epoch = epoch;
  }
  auto &s = mppState;
  const bool echo = s.sent238 && (uint32_t)(stamp - s.lastTx238Ms) <= 180u &&
                    memcmp(data, s.lastTx238Data, 6u) == 0 &&
                    (data[6] & 0xF0u) == (s.lastTx238Data[6] & 0xF0u);
  if (!echo) {
    s.stock238Valid = true;
    memcpy(s.stock238Data, data, 8u);
    s.stock238Counter = (uint8_t)((data[6] >> 4) & 0x0Fu);
    s.stock238Enum = mppDecodeSpeedEnumPure(data);
    s.stockCountry = mppDecodeCountryCodePure(data);
    s.stockRoadClass = mppDecodeRoadClassPure(data);
    s.stockDep = mppDecodeDependencyPure(data);
    s.stockControlledAccess = mppDecodeControlledAccessPure(data);
    s.stock238Ms = stamp;
    s.stock238RxCount++;
    s.follow238Pending = true;
    triggerFastFollow = (mppCfg.mode != MPP_MODE_OFF);
  }
  portEXIT_CRITICAL(&mppSpeedMux);
  if (triggerFastFollow) mppSpeedLimitService();
}

static void mppSpeedLimitService() {
  const uint32_t now = millis();
  if (!canTxBarrierMutex || xSemaphoreTake(canTxBarrierMutex, 0) != pdTRUE) return;
  const uint32_t epoch = canTxBarrierState.epoch;
  const bool transport = !canTxAdministrativeHold && !canUsbPassive() &&
                         p4CanAllRunning() && epoch != 0u && twaiNonSummonAdmissionOpen();
  const bool ap = lightingApSnapshot(now);

  portENTER_CRITICAL(&nagCtxMux);
  const bool speedValid = nagCtx.vehicleSpeedValid &&
                          lightingAgeOkPure(now, nagCtx.lastVehicleSpeedMs, 500u);
  const int32_t speedX100 = nagPartySpeedKphX100Pure(nagCtx.vehicleSpeedRaw);
  portEXIT_CRITICAL(&nagCtxMux);
  const uint16_t vehSpeedKph = (speedValid && speedX100 > 0) ? (uint16_t)(speedX100 / 100) : 0u;

  CanFrame out2f8 = {};
  out2f8.bus = P4_CHASSIS;
  out2f8.can_id = MPP_GPS_SPEED_ID;
  out2f8.can_dlc = 8u;
  bool send2f8 = false;

  CanFrame out238 = {};
  out238.bus = P4_CHASSIS;
  out238.can_id = MPP_MAP_DATA_ID;
  out238.can_dlc = 8u;
  bool send238 = false;

  portENTER_CRITICAL(&mppSpeedMux);
  auto &s = mppState;
  if (s.epoch != epoch) {
    s = MppSpeedLimitRuntime{};
    s.epoch = epoch;
  }
  s.vehSpeedValid = speedValid;
  s.vehSpeedKph = vehSpeedKph;

  const bool fresh2f8 = s.stock2f8Valid && s.stock2f8Ms != 0u &&
                        (uint32_t)(now - s.stock2f8Ms) <= 3000u;
  const bool fresh238 = s.stock238Valid && s.stock238Ms != 0u &&
                        (uint32_t)(now - s.stock238Ms) <= 2500u;
  const bool stockFresh = fresh2f8 || fresh238;

  const uint8_t stockEnum = (fresh2f8 && s.stock2f8Kph > 0u)
                                ? mppKphToEnumCeilPure(s.stock2f8Kph)
                                : (fresh238 ? s.stock238Enum : MPP_SPEED_ENUM_SNA);
  const uint8_t roadClass = fresh238 ? s.stockRoadClass : 0u;
  const uint8_t dep = fresh238 ? s.stockDep : 0u;
  const bool ctrlAcc = fresh238 ? s.stockControlledAccess : false;

  const MppEvalResultPure ev = mppEvaluatePure(
      mppCfg, s.tunnel, stockFresh, stockEnum, roadClass, dep,
      ctrlAcc, speedValid, vehSpeedKph, ap, now);
  const bool want = transport && ev.shouldOverride;
  s.active = want;
  s.tunnelActive = want && ev.tunnelActive;
  s.stockEnumUsed = stockFresh ? stockEnum : MPP_SPEED_ENUM_SNA;
  s.effectiveEnum = stockFresh ? ev.effectiveEnum : MPP_SPEED_ENUM_SNA;
  s.lastReason = ev.reason;

  if (want) {
    // 1) PRIMARY: 0x2F8 0 ms instant follow + 100 ms periodic keepalive (CHASSIS only)
    if (fresh2f8) {
      const bool due2f8Keepalive = !s.sent2f8 || (uint32_t)(now - s.lastTx2f8Ms) >= MPP_2F8_KEEPALIVE_MS;
      if (s.follow2f8Pending || due2f8Keepalive) {
        s.follow2f8Pending = false;
        memcpy(out2f8.data, s.stock2f8Data, 8u);
        mppApply2F8Pure(out2f8.data, ev.effectiveEnum);
        send2f8 = true;
      }
    }
    // 2) SECONDARY: 0x238 strict single 0 ms follow-frame on CHASSIS ONLY (NEVER BODY!)
    if (fresh238 && s.follow238Pending) {
      s.follow238Pending = false;
      memcpy(out238.data, s.stock238Data, 8u);
      const uint8_t nextCnt = (uint8_t)((s.stock238Counter + 1u) & 0x0Fu);
      mppApply238Pure(out238.data, ev.effectiveEnum, nextCnt);
      send238 = true;
    }
  } else {
    s.follow2f8Pending = false;
    s.follow238Pending = false;
  }
  portEXIT_CRITICAL(&mppSpeedMux);

  if (send2f8) {
    const esp_err_t res = p4CanSendFrame(&out2f8);
    portENTER_CRITICAL(&mppSpeedMux);
    if (res == ESP_OK) {
      s.tx2f8Ok++;
      s.sent2f8 = true;
      s.lastTx2f8Ms = now ? now : 1u;
      memcpy(s.lastTx2f8Data, out2f8.data, 8u);
    } else {
      s.tx2f8Fail++;
    }
    portEXIT_CRITICAL(&mppSpeedMux);
  }

  if (send238) {
    const esp_err_t res = p4CanSendFrame(&out238);
    portENTER_CRITICAL(&mppSpeedMux);
    if (res == ESP_OK) {
      s.tx238Ok++;
      s.sent238 = true;
      s.lastTx238Ms = now ? now : 1u;
      memcpy(s.lastTx238Data, out238.data, 8u);
    } else {
      s.tx238Fail++;
    }
    portEXIT_CRITICAL(&mppSpeedMux);
  }

  xSemaphoreGive(canTxBarrierMutex);
}

static String mppSpeedLimitJson() {
  const uint32_t now = millis();
  portENTER_CRITICAL(&mppSpeedMux);
  const MppConfigPure cfg = mppCfg;
  const bool fresh2f8 = mppState.stock2f8Valid && mppState.stock2f8Ms != 0u &&
                        (uint32_t)(now - mppState.stock2f8Ms) <= 3500u;
  const bool fresh238 = mppState.stock238Valid && mppState.stock238Ms != 0u &&
                        (uint32_t)(now - mppState.stock238Ms) <= 3000u;
  const bool fresh399 = mppState.dasFusedValid && mppState.dasFusedMs != 0u &&
                        (uint32_t)(now - mppState.dasFusedMs) <= 3000u;
  const uint16_t mpp2f8Kph = mppState.stock2f8Kph;
  const uint32_t rx2f8 = mppState.stock2f8RxCount;
  const uint8_t stockEnum = mppState.stockEnumUsed;
  const uint8_t stock238Enum = mppState.stock238Enum;
  const uint16_t stockCountry = mppState.stockCountry;
  const uint8_t stockRoadClass = mppState.stockRoadClass;
  const uint8_t stockDep = mppState.stockDep;
  const bool stockCtrlAcc = mppState.stockControlledAccess;
  const uint32_t rx238 = mppState.stock238RxCount;
  const uint16_t dasFusedKph = fresh399 ? mppState.dasFusedKph : 0u;
  const bool speedValid = mppState.vehSpeedValid;
  const uint16_t speedKph = mppState.vehSpeedKph;
  const bool cruiseArmed = mppState.tunnel.cruiseArmed;
  const bool tunnelActive = mppState.tunnelActive;
  const bool active = mppState.active;
  const uint8_t effEnum = mppState.effectiveEnum;
  const uint8_t reason = mppState.lastReason;
  const uint32_t tx2f8Ok = mppState.tx2f8Ok;
  const uint32_t tx2f8Fail = mppState.tx2f8Fail;
  const uint32_t tx238Ok = mppState.tx238Ok;
  const uint32_t tx238Fail = mppState.tx238Fail;
  portEXIT_CRITICAL(&mppSpeedMux);

  String json;
  JsonWriterArduino jw(json);
  jw.boolean("ok", true);
  jw.u32("mode", cfg.mode);
  jw.u32("tier0Enum", cfg.tier0Enum);
  jw.u32("tier0Kph", mppSpeedEnumToKphPure(cfg.tier0Enum));
  jw.u32("tier1Enum", cfg.tier1Enum);
  jw.u32("tier1Kph", mppSpeedEnumToKphPure(cfg.tier1Enum));
  jw.u32("tier2Enum", cfg.tier2Enum);
  jw.u32("tier2Kph", mppSpeedEnumToKphPure(cfg.tier2Enum));
  jw.u32("tier3Enum", cfg.tier3Enum);
  jw.u32("tier3Kph", mppSpeedEnumToKphPure(cfg.tier3Enum));
  jw.u32("fixedEnum", cfg.fixedEnum);
  jw.u32("fixedKph", mppSpeedEnumToKphPure(cfg.fixedEnum));
  jw.u32("offsetKph", cfg.offsetKph);
  jw.u32("lowGuardKph", cfg.lowGuardKph);
  jw.u32("tunnelGuardMode", cfg.tunnelGuardMode);
  jw.boolean("minorRoadGuard", cfg.minorRoadGuard);
  jw.boolean("onlyDuringAp", cfg.onlyDuringAp);
  jw.boolean("dualBus", false);
  jw.boolean("stockValid", fresh2f8 || fresh238);
  jw.u32("stockEnum", stockEnum);
  jw.u32("stockKph", mppSpeedEnumToKphPure(stockEnum));
  jw.boolean("mpp2f8Valid", fresh2f8);
  jw.u32("mpp2f8Kph", mpp2f8Kph);
  jw.u32("mpp2f8Rx", rx2f8);
  jw.u32("stock238Kph", fresh238 ? mppSpeedEnumToKphPure(stock238Enum) : 0u);
  jw.u32("dasFusedKph", dasFusedKph);
  jw.u32("stockCountry", stockCountry);
  jw.u32("stockRoadClass", stockRoadClass);
  jw.u32("stockDep", stockDep);
  jw.boolean("stockControlledAccess", stockCtrlAcc);
  jw.u32("stockRx", rx238);
  jw.boolean("vehSpeedValid", speedValid);
  jw.u32("vehSpeedKph", speedKph);
  jw.boolean("cruiseArmed", cruiseArmed);
  jw.boolean("tunnelActive", tunnelActive);
  jw.boolean("active", active);
  jw.u32("effectiveEnum", effEnum);
  jw.u32("effectiveKph", mppSpeedEnumToKphPure(effEnum));
  jw.string("reason", mppReasonStrPure(reason));
  jw.u32("txOk", tx2f8Ok + tx238Ok);
  jw.u32("txFail", tx2f8Fail + tx238Fail);
  jw.u32("tx2f8Ok", tx2f8Ok);
  jw.u32("tx238Ok", tx238Ok);
  jw.finish();
  return json;
}

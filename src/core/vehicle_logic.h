#include "../can/tesla_can_fields_pure.h"
#include "../fsd/vision_speed_control_pure.h"
#include "../fsd/summon_range_unlock_pure.h"
#pragma once
#include "../can/can_error_diag_macros.h"

static bool r79DmsApplyFinal(uint8_t *data);

// VEHICLE FEATURE LOGIC / R79 / SUMMON / ALC / VH RECORDER
// Kept in the same translation unit to preserve proven runtime behavior.

// ═══════════════════════════════════════════════════════════════
// R79 POLICY / SUMMON UNLOCK
// v3.6 beta 2: R79 is default-on after a real stock 0x3FD mux1 template
// is captured. Injection is suspended for positively confirmed manual
// Drive/Reverse. After AP disengagement, a separate hold blocks R79 until
// active AP, confirmed Summon or fresh real Park returns; boot policy is unchanged.
// bit19 is fixed 0; bit47 is 1 unless Legacy V12/V13 HW3 selects STOCK.
// bit18 remains an independent option.
// ═══════════════════════════════════════════════════════════════
static constexpr uint8_t R79LAB_ENABLE_CABIN_CAMERA_BIT =
    R79_DMS_ENABLE_CABIN_CAMERA_BIT_PURE;

static constexpr uint8_t R79LAB_TX_NONE = 0;
static constexpr uint8_t R79LAB_TX_IMMEDIATE = 1;
static constexpr uint8_t R79LAB_TX_PERIODIC = 2;
static constexpr uint8_t R79LAB_TX_RETRY = 3;

enum R79RuntimeTxState : uint8_t {
  R79_TX_STATE_ACTIVE = 0,
  R79_TX_STATE_SUSPENDED = 1,
  R79_TX_STATE_WAIT_TEMPLATE = 2,
  R79_TX_STATE_CAN_OFFLINE = 3,
  R79_TX_STATE_ADMIN_HOLD = 4,
  R79_TX_STATE_AP_BLOCKED = 5,
  R79_TX_STATE_AP_WAIT = 6,
  R79_TX_STATE_AP_UNKNOWN = 7
};

struct R79RuntimeStatus {
  uint8_t state;
  R79TxDecisionPure decision;
  bool gearValid;
  uint8_t gearRaw;
  bool dasValid;
  uint8_t dasState4;
  bool summonSessionActive;
  bool remoteStartupEvidence;
  bool manualLatchActive;
  bool postApOffHold;
  R79ApGateDecisionPure apGate;
};

// AP control is opt-in; configuration and session are protected by stateMux.
static R79ApGateConfigPure r79ApGateConfig = {false, R79_AP_GATE_BLOCK_PURE, 2u};
static R79ApGateSessionPure r79ApGateSession = {};
static volatile uint32_t r79ApGateGeneration = 1u;
// Native guard reads only this atomic internal-RAM deadline. stateMux owns
// publication and the previous permission decision; no ISR locks/state decode.
static DRAM_ATTR volatile uint32_t r79NativeApDeadlineMs = 0u;
static bool r79NativeApAllowed = false;
static DRAM_ATTR volatile uint32_t r79NativeRetryGeneration = 1u;
static DRAM_ATTR volatile uint32_t r79NativeRetryDeadlineMs = 0u;
static bool r79NativeRetryAllowed = false; // stateMux owns publication.
static constexpr uint32_t R79_AP_DAS_FRESH_MS = 3000u;

static portMUX_TYPE r79LabMux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint8_t r79Bit18Policy = R79_BIT18_DEFAULT_PURE;
static volatile uint8_t r79TransportMode = R79_MODE_DEFAULT_PURE;
static volatile bool visionControlRequestDisabledState = false;
static volatile uint8_t visionControlBus = VISION_CONTROL_CHASSIS_PURE;
static VisionControlStockPure visionControlStock[2] = {};
static volatile uint32_t visionControlTxOk = 0u, visionControlTxFail = 0u;
static volatile uint32_t visionControlGeneration = 1u;

static portMUX_TYPE summonRangeMux = portMUX_INITIALIZER_UNLOCKED;
static bool summonRangeEnabled = false;
static bool summonRangeCarPosValid = false;
static uint8_t summonRangeCarPosRaw[8] = {};
static uint32_t summonRangeCarPosMs = 0u, summonRangeCarPosEpoch = 0u, summonRangeCarPosRx = 0u;
static bool summonRangeLastGoodCarPosValid = false;
static uint8_t summonRangeLastGoodCarPosRaw[8] = {};
static uint32_t summonRangeWakeEpoch = 0u, summonRangeWakeEpochMs = 0u;
static bool summonRangePhoneStockValid = false;
static uint8_t summonRangePhoneStockRaw[8] = {};
static uint32_t summonRangePhoneStockMs = 0u, summonRangePhoneStockEpoch = 0u, summonRangePhoneStockRx = 0u;
static uint32_t summonRangeStockPrevMs = 0u, summonRangeStockPeriodMs = 0u, summonRangeBackoffUntilMs = 0u;
static uint32_t summonRangeGoalRx = 0u;
static bool summonRangeTxLastValid = false;
static uint8_t summonRangeTxLastRaw[8] = {};
static uint32_t summonRangeTxLastMs = 0u, summonRangeTxOk = 0u, summonRangeTxFail = 0u;

static inline bool summonRangeSupported() {
  return !vehicleProfileSetupMode && !vehicleProfileNvsError && activeCanBIsChassis();
}

static inline bool summonRangeEnabledSnapshot() {
  portENTER_CRITICAL(&summonRangeMux);
  const bool en = summonRangeEnabled;
  portEXIT_CRITICAL(&summonRangeMux);
  return en;
}

static inline bool summonRangeBusHealthyForTx() {
  twai_status_info_t st{};
  if (!p4CanHandleB() || twai_get_status_info_v2(p4CanHandleB(), &st) != ESP_OK) return false;
  return st.state == TWAI_STATE_RUNNING && st.tx_error_counter < 32u;
}

static bool summonRangeTrySendLocked(uint32_t nowMs, uint32_t epoch, bool periodic, bool busHealthy) {
  if (!summonRangeEnabled || !summonRangeSupported() ||
      !twaiReady || !p4CanOnline[p4CanBusB()] || !p4CanAllRunning() ||
      canTxAdministrativeHold || canUsbPassive() || epoch == 0u) {
    return false;
  }
  if (!busHealthy) {
    summonRangeBackoffUntilMs = (nowMs ? nowMs : 1u) + SUMMON_RANGE_ERROR_BACKOFF_MS;
    return false;
  }
  if (summonRangeBackoffUntilMs != 0u &&
      (int32_t)(nowMs - summonRangeBackoffUntilMs) < 0) {
    return false;
  }
  if (summonRangeWakeEpoch != epoch) {
    summonRangeWakeEpoch = epoch;
    summonRangeWakeEpochMs = nowMs ? nowMs : 1u;
  }
  const bool carPosFresh = summonRangeCarPosValid && summonRangeCarPosEpoch == epoch &&
      (uint32_t)(nowMs - summonRangeCarPosMs) <= SUMMON_RANGE_STALE_MS;
  const bool wakeCacheUsable = !carPosFresh && summonRangeLastGoodCarPosValid &&
      (uint32_t)(nowMs - summonRangeWakeEpochMs) <= SUMMON_RANGE_WAKE_CACHE_MS;
  if (!carPosFresh && !wakeCacheUsable) {
    return false;
  }
  const uint8_t *effectiveCarPos = carPosFresh ? summonRangeCarPosRaw : summonRangeLastGoodCarPosRaw;
  if (!summonRangePhoneStockValid || summonRangePhoneStockEpoch != epoch ||
      (uint32_t)(nowMs - summonRangePhoneStockMs) > SUMMON_RANGE_STALE_MS) {
    return false;
  }
  if (periodic) {
    if (summonRangeTxLastMs != 0u &&
        (uint32_t)(nowMs - summonRangeTxLastMs) < SUMMON_RANGE_PERIOD_MS) {
      return false;
    }
    if (!summonRangePeriodicSafePure(nowMs, summonRangePhoneStockMs,
                                     summonRangeStockPeriodMs, summonRangeBackoffUntilMs)) {
      return false;
    }
  }
  twai_message_t out = {};
  out.identifier = SUMMON_RANGE_PHONE_POS_ID;
  out.data_length_code = 8u;
  // 允许正常 CAN 仲裁重传（已有 busHealthy TEC<32 与 5s 原车心跳门控防 BUS_OFF），
  // 避免 ss=1 在低优先级 0x3DB 遇到高优先级帧时大量丢帧并触发退避露出原车手机位置。
  out.ss = 0;
  if (!summonRangeApplyPure(effectiveCarPos, summonRangePhoneStockRaw, out.data)) {
    return false;
  }
  const esp_err_t err = p4CanSendB(&out, 0);
  if (err == ESP_OK) {
    memcpy(summonRangeTxLastRaw, out.data, 8u);
    summonRangeTxLastValid = true;
    summonRangeTxLastMs = nowMs ? nowMs : 1u;
    if (summonRangeTxOk != UINT32_MAX) ++summonRangeTxOk;
    return true;
  }
  summonRangeBackoffUntilMs = (nowMs ? nowMs : 1u) + SUMMON_RANGE_ERROR_BACKOFF_MS;
  if (summonRangeTxFail != UINT32_MAX) ++summonRangeTxFail;
  return false;
}

static inline void summonRangeObserve309(const twai_message_t &src, uint32_t epoch, uint32_t nowMs) {
  if (!summonRangeSupported() || src.extd || src.rtr || src.identifier != SUMMON_RANGE_CAR_POS_ID ||
      src.data_length_code != 8u || epoch == 0u) return;
  portENTER_CRITICAL(&summonRangeMux);
  if (summonRangeCoordsNonZeroPure(src.data)) {
    memcpy(summonRangeLastGoodCarPosRaw, src.data, 8u);
    summonRangeLastGoodCarPosValid = true;
    memcpy(summonRangeCarPosRaw, src.data, 8u);
    summonRangeCarPosValid = true;
    summonRangeCarPosMs = nowMs ? nowMs : 1u;
    summonRangeCarPosEpoch = epoch;
  }
  if (summonRangeCarPosRx != UINT32_MAX) ++summonRangeCarPosRx;
  portEXIT_CRITICAL(&summonRangeMux);
}

static inline void summonRangeObserve3DC(const twai_message_t &src) {
  if (!summonRangeSupported() || src.extd || src.rtr || src.identifier != SUMMON_RANGE_GOAL_POS_ID ||
      src.data_length_code != 8u) return;
  portENTER_CRITICAL(&summonRangeMux);
  if (summonRangeGoalRx != UINT32_MAX) ++summonRangeGoalRx;
  portEXIT_CRITICAL(&summonRangeMux);
}

static inline void summonRangeObserve3DBAndFollow(const twai_message_t &src, uint32_t epoch, uint32_t nowMs) {
  if (!summonRangeSupported() || src.extd || src.rtr || src.identifier != SUMMON_RANGE_PHONE_POS_ID ||
      src.data_length_code != 8u || epoch == 0u) return;
  const bool busHealthy = summonRangeBusHealthyForTx();
  portENTER_CRITICAL(&summonRangeMux);
  const bool echo = summonRangeTxLastValid &&
      (uint32_t)(nowMs - summonRangeTxLastMs) < 150u &&
      memcmp(src.data, summonRangeTxLastRaw, 8u) == 0;
  if (!echo) {
    const uint32_t ts = nowMs ? nowMs : 1u;
    if (summonRangeStockPrevMs != 0u && ts > summonRangeStockPrevMs) {
      const uint32_t dt = (uint32_t)(ts - summonRangeStockPrevMs);
      if (dt >= SUMMON_RANGE_MIN_PERIOD_MS && dt <= SUMMON_RANGE_MAX_PERIOD_MS) {
        summonRangeStockPeriodMs = dt;
      }
    }
    summonRangeStockPrevMs = ts;
    memcpy(summonRangePhoneStockRaw, src.data, 8u);
    summonRangePhoneStockValid = true;
    summonRangePhoneStockMs = ts;
    summonRangePhoneStockEpoch = epoch;
    if (summonRangePhoneStockRx != UINT32_MAX) ++summonRangePhoneStockRx;
    (void)summonRangeTrySendLocked(nowMs, epoch, false, busHealthy);
  }
  portEXIT_CRITICAL(&summonRangeMux);
}

static inline void summonRangeServiceTick(uint32_t nowMs, uint32_t epoch) {
  if (!summonRangeEnabledSnapshot() || !summonRangeSupported()) return;
  const bool busHealthy = summonRangeBusHealthyForTx();
  portENTER_CRITICAL(&summonRangeMux);
  (void)summonRangeTrySendLocked(nowMs, epoch, true, busHealthy);
  portEXIT_CRITICAL(&summonRangeMux);
}
static bool visionControlApplyFinal(uint8_t *data, uint8_t bus);
static void visionControlRecordTx(bool changed, uint8_t bus, bool ok);
static void visionControlCacheStock(uint8_t bus, const uint8_t *raw, uint32_t epoch, uint32_t receivedMs);
static volatile uint8_t r79Mode1TxWaitMode = R79_MODE1_WAIT_DEFAULT_PURE;
static volatile bool r79Mode1ReinjectEnabled = true;
static volatile uint32_t r79Mode1PostMux2Generation = 1u;
static volatile uint16_t r79Mode1DelayMs = R79_FIXED_QUIET_DELAY_MS_PURE;
static volatile bool r79Mode2ReinjectEnabled = false;
static volatile uint16_t r79Mode2DelayMs = R79_MODE2_DELAY_DEFAULT_MS_PURE;
// Production DMS bit43 policy is owned by NagConfig. These counters are kept
// separate from R79 so a best-effort DMS-only fallback cannot affect R79
// deadlines, retry accounting, or last-success timestamps.
static volatile uint32_t r79DmsOnlyTxOk = 0;
static volatile uint32_t r79DmsOnlyTxFail = 0;
static volatile uint32_t r79DmsOnlyBlockedByR79 = 0;
static volatile uint32_t r79LabLastTxMs = 0;
static volatile uint32_t r79LabBit43Rx0 = 0;
static volatile uint32_t r79LabBit43Rx1 = 0;
static volatile uint32_t r79LabBit43Changes = 0;
static volatile uint32_t r79LabPeriodicTxOk = 0;
static volatile uint32_t r79LabPeriodicTxFail = 0;
static volatile bool r79RetryPending = false;
static volatile uint8_t r79RetryIndex = 0;
static volatile uint8_t r79RetryOriginKind = R79LAB_TX_NONE;
static volatile uint32_t r79RetryDueMs = 0;
static volatile uint32_t r79RetryGeneration = 0u;
static bool r79RetryApOnly = false;
static uint32_t r79RetryApGeneration = 0u;
static volatile uint32_t r79RetryScheduled = 0;
static volatile uint32_t r79RetryTxOk = 0;
static volatile uint32_t r79RetryTxFail = 0;
static volatile uint32_t r79RetryExhausted = 0;
static volatile uint32_t r79LastRetryMs = 0;
static volatile uint32_t r79EmergencyQueueFlushCount = 0;
static volatile uint32_t r79FlushTriggeredRetryOk = 0;
static volatile uint32_t r79FlushTriggeredRetryFail = 0;
static R79FixedQuietStatePure r79FixedQuietState = {};
static R79Mode2DelayedStatePure r79Mode2DelayedState = {};
static volatile uint32_t r79QuietArmCount = 0;
static volatile uint32_t r79QuietFireCount = 0;
static volatile uint32_t r79QuietGuardSkip = 0;
static volatile bool r79LabLastTxValid = false;
static volatile bool r79LabStockValid = false;
static volatile uint8_t r79LabStockCabinCamera = 0;
static volatile uint8_t r79LabEffectiveCabinCamera = 0;
static volatile uint32_t r79Lab3fdRx = 0;
static volatile uint32_t r79LabLastStockMs = 0;
static volatile uint32_t r79LabTxOk = 0;
static volatile uint32_t r79LabTxFail = 0;
static volatile uint32_t r79FastEchoAttempts = 0;
static volatile uint32_t r79FastEchoTxOk = 0;
static volatile uint32_t r79FastEchoTxFail = 0;
static uint8_t r79LabLastStockRaw[8] = {0};

static R79RuntimeStatus r79RuntimeStatusSnapshot(uint32_t now);
static void r79LabRecordTxResult(bool ok, const twai_message_t &out, uint8_t txKind);
static bool r79LabTransmitShadow(const uint8_t *stock, uint8_t txKind,
                                 uint32_t hardDeadlineMs,
                                 uint32_t expectedGeneration);
static bool r79FixedFastEcho(const twai_message_t &src);
static void r79FixedObserveStock(uint8_t mux, uint32_t nowMs);
static void r79FixedTick();
static void r79Mode2Tick();
static bool r79Mode2FastEcho(const twai_message_t &src);
static void r79Mode2ObserveStock(uint8_t mux, uint32_t nowMs);
static bool r79ProcessStockFrame(const twai_message_t &src, uint8_t mux,
                                 uint32_t nowMs);
static void r79TransportTick();
static bool r79CopyLatestStock(uint8_t out[8]);
static void r79LabRetryTick();
static bool r79LabTransmitOnce(const uint8_t *stock, uint32_t now,
                               uint8_t txKind, esp_err_t *errOut = nullptr,
                               uint16_t waitMs = R79_FIXED_FAST_WAIT_MS_PURE,
                               const volatile uint32_t *generation = nullptr,
                               uint32_t expectedGeneration = 0u,
                               const uint32_t *hardDeadline = nullptr,
                               const uint32_t *retryAuthorityGeneration = nullptr);

// ═══════════════════════════════════════════════════════════════
// SUMMON MONITOR / VH OVERLAYS (CAN B - TWAI)
// ═══════════════════════════════════════════════════════════════

static inline uint8_t readMuxID(const uint8_t *data) {
    return data[0] & 0x07;
}

static inline bool getBit(const uint8_t *data, int bit) {
    return (data[bit / 8] >> (bit % 8)) & 0x01;
}
static inline void setBit(uint8_t *data, int bit, bool val) {
    uint8_t mask = (uint8_t)(1U << (bit % 8));
    if (val) data[bit / 8] |=  mask;
    else     data[bit / 8] &= ~mask;
}

static bool r79DmsWorkPendingSnapshot();

// This helper is only used for physical CAN B clones. Body never overlays CAN B.
// The display-only/DMS/ULC stock clones use the ordinary epoch/freshness and
// non-Summon admission rules. They never apply the R79 bit18/19/47 transform.
// Admit only onto idle hardware: a queued stock clone can outlive a later R79 TX.
static esp_err_t mux1DisplayTransmit(const twai_message_t *msg,
                                     uint32_t expectedEpoch,
                                     uint8_t requiredFreshMask,
                                     bool requireVisionChange,
                                     uint32_t receivedMs = (uint32_t)millis(),
                                     bool requireDms = false) {
  if (!msg || msg->extd || msg->rtr || msg->identifier != 0x3FDu ||
      msg->data_length_code != 8u || readMuxID(msg->data) != 1u) return ESP_ERR_INVALID_ARG;
  uint8_t diagnosticReason = p4_r79_timing::NONE;
  const uint32_t displayGeneration = __atomic_load_n(&r79ApGateGeneration, __ATOMIC_ACQUIRE);
  if (!canTxBarrierMutex || xSemaphoreTake(canTxBarrierMutex, 0) != pdTRUE) {
    p4R79TimingGateRejected(p4CanBusB(), msg, 0u, ESP_ERR_INVALID_STATE, p4_r79_timing::BARRIER_BUSY, p4CanReadinessMask());
    return ESP_ERR_INVALID_STATE;
  }
  twai_message_t out = *msg;
  esp_err_t err = ESP_ERR_INVALID_STATE;
  bool timingDriverCalled = false;
  if (p4_r79_timing::check(!canTxAdministrativeHold, p4_r79_timing::ADMIN_HOLD, diagnosticReason) && p4_r79_timing::check(twaiReady, p4_r79_timing::TRANSPORT_NOT_READY, diagnosticReason) &&
      p4_r79_timing::check(vehicleProfileTopologyValid(activeVehicleProfile, activeVehicleTopology), p4_r79_timing::INVALID_PROFILE, diagnosticReason) &&
      p4_r79_timing::check(canTxBarrierAllowsMaskedPure(canTxBarrierState, expectedEpoch, requiredFreshMask), p4_r79_timing::REQUIRED_FRESHNESS, diagnosticReason) &&
      p4_r79_timing::check(twaiNonSummonAdmissionOpen(), p4_r79_timing::NON_SUMMON_ADMISSION, diagnosticReason)) {
    const bool displayGenerationValid = displayGeneration ==
        __atomic_load_n(&r79ApGateGeneration, __ATOMIC_ACQUIRE);
    const bool stockFresh = (uint32_t)((uint32_t)millis() - receivedMs) <= VISION_CONTROL_FRESH_MS_PURE;
    const bool visionChanged = stockFresh && visionControlApplyFinal(out.data, VISION_CONTROL_CHASSIS_PURE);
    const bool dmsChanged = r79DmsApplyFinal(out.data);
    if (p4_r79_timing::check((!requireDms || dmsChanged), p4_r79_timing::NO_OVERLAY_CHANGE, diagnosticReason) &&
        p4_r79_timing::check((!requireVisionChange || (displayGenerationValid && visionChanged)),
            !displayGenerationValid ? p4_r79_timing::GENERATION_CHANGED :
            !stockFresh ? p4_r79_timing::STOCK_TOO_OLD : p4_r79_timing::NO_OVERLAY_CHANGE, diagnosticReason)) {
      timingDriverCalled = true;
      err = p4CanSendMux1B(&out);
      canBTraceRecordTx(&out, err);

      visionControlRecordTx(visionChanged, VISION_CONTROL_CHASSIS_PURE, err == ESP_OK);
    }
  }
  xSemaphoreGive(canTxBarrierMutex);
  if (!timingDriverCalled) p4R79TimingGateRejected(p4CanBusB(), msg, 0u, err, diagnosticReason, p4CanReadinessMask());
  return err;
}

// canTxBarrierMutex is held by the caller.
static void mux1CancelPendingLocked() {
  portENTER_CRITICAL(&r79LabMux);
  __atomic_add_fetch(&r79ApGateGeneration, 1u, __ATOMIC_ACQ_REL);
  __atomic_add_fetch(&r79Mode1PostMux2Generation, 1u, __ATOMIC_ACQ_REL);
  r79FixedQuietState = {};
  r79RetryPending = false;
  r79RetryIndex = 0u;
  r79RetryOriginKind = R79LAB_TX_NONE;
  r79RetryDueMs = 0u;
  r79RetryGeneration = 0u;
  r79RetryApOnly = false;
  r79RetryApGeneration = 0u;
  portEXIT_CRITICAL(&r79LabMux);
}

static bool driverMonitoringControlSnapshot() {
  portENTER_CRITICAL(&driverMonitoringControlMux);
  const bool enabled = driverMonitoringDisableEnabled;
  portEXIT_CRITICAL(&driverMonitoringControlMux);
  return enabled;
}

static uint8_t driverMonitoringDelaySnapshot() {
  portENTER_CRITICAL(&driverMonitoringControlMux);
  const uint8_t delaySec = driverMonitoringDelaySec;
  portEXIT_CRITICAL(&driverMonitoringControlMux);
  return delaySec;
}

static uint32_t driverMonitoringDelayRemainingMsSnapshot(uint32_t nowMs);

static bool isaSuppressionControlSnapshot() {
  portENTER_CRITICAL(&isaSuppressionControlMux);
  const bool enabled = isaSuppressionEnabled;
  portEXIT_CRITICAL(&isaSuppressionControlMux);
  return enabled;
}

static void isaSuppressionControlSnapshot(bool &enabledOut,
                                          uint32_t &generationOut) {
  portENTER_CRITICAL(&isaSuppressionControlMux);
  enabledOut = isaSuppressionEnabled;
  generationOut = __atomic_load_n(
      &isaSuppressionGeneration, __ATOMIC_ACQUIRE);
  portEXIT_CRITICAL(&isaSuppressionControlMux);
}

static bool isaSuppressionControlActive() {
  bool apValid, apActive;
  nagApGateSnapshot(apValid, apActive);
  return isaSuppressionControlSnapshot() && activeProfileIsaSuppressionSupported() &&
      apValid && apActive;
}

// 定义放在 gateParked / gateSummoning 之后（见下方 refreshSummonDerivedStateLocked 之前）。
static bool r79DmsControlActive();

static inline bool r79DmsApplyFinal(uint8_t *data) {
  return r79DmsApplyFinalOverlayPure(data, r79DmsControlActive());
}

static const char* r79RuntimeStateName(uint8_t state) {
  switch (state) {
    case R79_TX_STATE_ACTIVE: return "ACTIVE";
    case R79_TX_STATE_SUSPENDED: return "SUSPENDED";
    case R79_TX_STATE_WAIT_TEMPLATE: return "WAIT TEMPLATE";
    case R79_TX_STATE_CAN_OFFLINE: return "CAN OFFLINE";
    case R79_TX_STATE_ADMIN_HOLD: return "ADMIN HOLD";
    case R79_TX_STATE_AP_BLOCKED: return "AP BLOCKED";
    case R79_TX_STATE_AP_WAIT: return "AP WAIT";
    case R79_TX_STATE_AP_UNKNOWN: return "AP UNKNOWN";
    default: return "UNKNOWN";
  }
}

static const char* r79GearName(uint8_t raw) {
  switch (raw) {
    case TESLA_GEAR_P: return "P";
    case TESLA_GEAR_R: return "R";
    case TESLA_GEAR_N: return "N";
    case TESLA_GEAR_D: return "D";
    default: return "UNKNOWN";
  }
}

static void r79LabObserve3fdMux1(const uint8_t *data, uint8_t dlc) {
  if (!data || dlc < 8) return;
  const uint32_t now = (uint32_t)millis();
  const uint8_t cabin = getBit(data, R79LAB_ENABLE_CABIN_CAMERA_BIT) ? 1 : 0;
  portENTER_CRITICAL(&r79LabMux);
  if (r79LabStockValid && cabin != r79LabStockCabinCamera)
    r79LabBit43Changes++;
  if (cabin) r79LabBit43Rx1++; else r79LabBit43Rx0++;
  r79LabStockValid = true;
  r79LabStockCabinCamera = cabin;
  r79Lab3fdRx++;
  r79LabLastStockMs = now;
  memcpy(r79LabLastStockRaw, data, 8);
  // Do NOT overwrite LAST TX here. Stock RX and our last injected frame are
  // deliberately independent so the LAB UI cannot flicker STOCK -> STOCK
  // between successful reassertions.
  portEXIT_CRITICAL(&r79LabMux);

  // Fast Echo runs before capture/decoder work. This observer updates only the
  // accepted stock template and production counters afterward.
}

static void r79LabRecordTxResult(bool ok, const twai_message_t &out, uint8_t txKind) {
  const bool dmsActiveNow = ok ? r79DmsControlActive() : false;
  portENTER_CRITICAL(&r79LabMux);
  if (ok) r79LabTxOk++; else r79LabTxFail++;
  if (txKind == R79LAB_TX_PERIODIC) {
    if (ok) r79LabPeriodicTxOk++; else r79LabPeriodicTxFail++;
  }
  if (ok && out.data_length_code >= 8) {
    r79LabLastTxValid = true;
    r79LabLastTxMs = (uint32_t)millis();
    r79LabEffectiveCabinCamera = dmsActiveNow ? 0 : (getBit(out.data, R79LAB_ENABLE_CABIN_CAMERA_BIT) ? 1 : 0);
  }
  portEXIT_CRITICAL(&r79LabMux);
}
static inline uint8_t readVehicleGear(const uint8_t *data) {
    return (data[2] >> 5) & 0x07;
}
static inline int gearState(uint8_t gear) {
    if (gear == TESLA_GEAR_P) return 1;
    if (gear == TESLA_GEAR_R || gear == TESLA_GEAR_N || gear == TESLA_GEAR_D) return 0;
    return -1;
}
static inline uint8_t readDASState4(const uint8_t *data) {
    return dasStatus399ReadApStatePure(data);
}
// Public Tesla DBCs map DAS_autoLaneChangeState to little-endian bit 46, len 5
// in DAS_status (0x399 / decimal 921). For an 8-byte frame this is:
//   data[5] bits 6..7 -> state bits 0..1
//   data[6] bits 0..2 -> state bits 2..4
static inline uint8_t readDASAutoLaneChangeState(const uint8_t *data) {
    return das399ReadAlcPure(data);
}

static volatile bool gateAPActive  = false;
static volatile bool gateNOAActive = false;   // raw DAS_autopilotState == ACTIVE_NAV (5)
static volatile uint8_t dasAutopilotState4 = 0xFF; // low nibble of Party-CAN 0x399 byte0
static volatile bool dasAutopilotStateValid = false; // latched until CAN A recovery / next valid 0x399
static volatile uint32_t lastDASStatusMillis = 0;  // diagnostic age only; not a functional AP timeout
// Presentation-only cache. Hard CAN reinitialization may retain the last
// confirmed AP label briefly while every functional AP gate remains invalid.
static ApDisplayHoldPure apDisplayHold = {};

// NAG right-speed assistance. Torque mode restores the former independently
// configurable periodic pulse and can use either the four-step V8.2 waveform
// or the compact +1/-1 pair. TSL9 periodic injection is opt-in and only valid
// while Right Speed is selected. The timer-owned TSL9 input scheduler is the
// sole producer for both methods so warning, periodic, cleanup, and retries
// cannot overlap.
static constexpr uint8_t NAG_RIGHT_SCROLL_PATTERN_FOUR_STEP = 0u;
static constexpr uint8_t NAG_RIGHT_SCROLL_PATTERN_PAIR = 1u;
static constexpr uint8_t NAG_RIGHT_SCROLL_PATTERN_DEFAULT =
    NAG_RIGHT_SCROLL_PATTERN_PAIR;
static portMUX_TYPE nagRightScrollMux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool nagTorqueRightScrollEnabled = false;
static volatile uint16_t nagTorqueRightScrollIntervalSeconds =
    AP_RIGHT_SCROLL_DEFAULT_INTERVAL_S_PURE;
static volatile uint8_t nagTorqueRightScrollPattern =
    NAG_RIGHT_SCROLL_PATTERN_DEFAULT;
static volatile bool nagTsl9RightPeriodicEnabled = false;
static volatile uint16_t nagTsl9RightPeriodicIntervalSeconds =
    AP_RIGHT_SCROLL_DEFAULT_INTERVAL_S_PURE;

static inline uint8_t nagRightScrollPatternSanitize(uint8_t pattern) {
  return pattern == NAG_RIGHT_SCROLL_PATTERN_FOUR_STEP
      ? NAG_RIGHT_SCROLL_PATTERN_FOUR_STEP
      : NAG_RIGHT_SCROLL_PATTERN_PAIR;
}

static volatile bool gateParked    = true;
static volatile bool gateSummoning = false;

static uint32_t driverMonitoringDelayRemainingMsSnapshot(uint32_t nowMs) {
  const bool enabled = driverMonitoringControlSnapshot();
  if (!enabled || !activeProfileDmsNagSupported()) return 0u;
  const uint8_t delaySec = driverMonitoringDelaySnapshot();
  if (delaySec == 0u) return 0u;
  bool apValid, apActive;
  uint32_t enteredMs;
  portENTER_CRITICAL(&stateMux);
  apValid = dasAutopilotStateValid;
  apActive = gateAPActive;
  enteredMs = driverMonitoringApEnteredMs;
  portEXIT_CRITICAL(&stateMux);
  if (!apValid || !apActive) return 0u;
  return driverMonitoringDelayRemainingMsPure(delaySec, apActive, enteredMs, nowMs);
}

static bool r79DmsControlActive() {
  bool apValid, apActive;
  uint32_t apEnteredMs;
  portENTER_CRITICAL(&stateMux);
  apValid = dasAutopilotStateValid;
  apActive = gateAPActive;
  apEnteredMs = driverMonitoringApEnteredMs;
  portEXIT_CRITICAL(&stateMux);
  // 召唤会话期间 DMS 抑制整体不工作：既不叠加到 R79 帧，也不走
  // r79DmsOnlyTransmit() 单独克隆 0x3FD mux1。召唤期 DAS 报 AP 激活，
  // 否则 DMS-only 路径会绕过 R79 的召唤门继续往 0x3FD 灌 cabin-camera
  // 位，车把它读成"驾驶员在场/干预"，随即以"巡航控制已禁用"中止召唤。
  // 实车 A/B（2026-11-30）：DMS 抑制开 → 召唤不动；关 → 召唤正常。
  bool summonConfirmed;
  portENTER_CRITICAL(&stateMux);
  summonConfirmed = gateSummoning || gateParked;
  portEXIT_CRITICAL(&stateMux);
  if (summonConfirmed) return false;
  return driverMonitoringDisablePolicyWithDelayPure(
      driverMonitoringControlSnapshot(), activeProfileDmsNagSupported(),
      apValid, apActive, driverMonitoringDelaySnapshot(), apEnteredMs,
      (uint32_t)millis());
}
static volatile bool sprSeen  = false;
static volatile bool lastAca  = false;
static volatile bool acaValid = false;
static volatile uint32_t lastAcaMillis = 0;
static volatile bool sprValid = false;
static volatile uint32_t lastSprMillis = 0;
static volatile uint8_t lastSprRaw = 0;
static volatile uint32_t last280Millis = 0;
static constexpr uint32_t PARKED_TIMEOUT_MS = 5000;
static volatile uint8_t summonGearSource = SUMMON_GEAR_NONE;
static volatile uint32_t summonGearObservedMs = 0;
// Confirmed gear is RAM-only and scoped to the current MCU boot/profile. A real
// decoded P or D/R/N updates it; source silence and local CAN recovery do not.
// This preserves remote wake compatibility without ever letting timeout turn a
// confirmed D/R/N back into PARK.
static SummonConfirmedGearLatchPure summonConfirmedGearLatch = {};
static volatile uint32_t summonConfirmedGearTransitions = 0;

// Fresh source observations remain explicit. These windows are not R79
// authorization gates. They are used only to avoid declaring a Summon startup
// transition as manual driving before the sticky ACA+SPR session is confirmed.
static constexpr uint32_t SUMMON_GEAR_FRESH_MS = 3000;
static constexpr uint32_t SUMMON_ACA_FRESH_MS = 750;
static constexpr uint32_t SUMMON_SPR_FRESH_MS = 2500;

// Raw gear observations used by both Summon diagnostics and the R79 manual
// suppression latch. 0x118 is primary; 0x186 is profile-gated fallback.
static volatile int8_t gear118State = -1;
static volatile int8_t gear186State = -1;
static volatile uint8_t gear118Raw = TESLA_GEAR_INVALID;
static volatile uint8_t gear186Raw = TESLA_GEAR_INVALID;
static volatile uint32_t gear118Ms = 0;
static volatile uint32_t gear186Ms = 0;

// v3.6b2: once manual D/R is positively confirmed, keep R79 suspended across
// transient unknown DAS/gear observations. AP, confirmed Summon, P/N, profile
// reset or relevant CAN recovery clears this latch.
static R79ManualSuppressionPure r79ManualSuppression = {};
// stateMux owns this transition latch. D/R confirmation, unknown gear and the
// manual-driving override cannot reopen it after a received AP disengagement.
static bool r79PostApOffHold = false;

static volatile uint32_t sumTxOk     = 0;
static volatile uint32_t sumTxFail   = 0;
static volatile uint32_t sumRx280    = 0;
static volatile uint32_t sumRx390    = 0;
static volatile uint32_t sumRx921    = 0;
static volatile uint32_t sumRx1016   = 0;
// ═══════════════════════════════════════════════════════════════
// ADVANCED EAP — MODEL YL SPLIT-BUS ROUTING
//   CAN A / TWAI / Party CAN : RX DAS_visualDebug.behaviorType (0x24A, DLC 8)
//   CAN B / TWAI / VH CAN      : RX/TX SCCM_turnIndicatorStalkStatus (0x249, DLC 4)
//   CAN B / TWAI / VH CAN      : RX-only UI_driverAssistControl (0x3F8) for SPR / passive telemetry
//
// Model YL also carries numeric ID 0x24A on VH CAN with DLC 4. That is a
// different bus-local frame and MUST NOT be used as DAS_visualDebug.
// ═══════════════════════════════════════════════════════════════

#define LEFTSTALK_ID      0x249
#define VISUAL_DEBUG_ID   0x24A
#define DRIVER_ASSIST_ID  0x3F8
#define UI_CHASSIS_CONTROL_ID 0x293
#define UI_POWERTRAIN_ID   0x334
#define VCLEFT_SWITCH_ID   0x3C2
#define DOOR_SWITCH_ID     0x102
#define VCLEFT_SWITCH_MUX1 1
#define VCLEFT_SWITCH_SNA  0
#define VCLEFT_SWITCH_OFF  1
#define VCLEFT_SWITCH_ON   2

#define STALK_IDLE    0
#define STALK_UP_1    2
#define STALK_DOWN_1  6  // Model YL stock capture: left soft stalk

#define BLINKA_TX_PERIOD_MS          20
#define BLINKA_PULSE_MS              350
#define BLINKA_S3XY_STOCK_TIMEOUT_MS 250

static portMUX_TYPE blinkAMux = portMUX_INITIALIZER_UNLOCKED;

// Real SCCM 0x249 template & rolling-counter alignment for direct S3XY turn-signal/lane-change buttons.
static volatile uint32_t rx249 = 0;
static volatile uint8_t realCounter = 0;
static volatile uint8_t realTurn = 0;
static volatile uint8_t realCksum = 0;
static volatile bool cksumSelfTest = true;
static volatile bool seen249 = false;
static volatile uint8_t blinkACounter = 0;
static volatile uint8_t realDlc = 0;
static uint8_t realRaw249[8] = {0};

static volatile uint8_t activeTurn = STALK_IDLE;
static volatile uint8_t oneShotTurn = STALK_IDLE;
static volatile bool oneShotDirect = false;
static volatile uint32_t oneShotUntil = 0;
static volatile uint32_t oneShotReleaseAt = 0;
static volatile uint8_t oneShotSource = BLINKER_TX_SOURCE_NONE_PURE;
static BlinkerTxRequestStatePure blinkerTxRequestState = {};
static volatile uint32_t blkATxOk = 0;
static volatile uint32_t blkATxFail = 0;

static volatile bool r79LastAuthorizationOpen = false;

static bool txBarrierLock() {
  return canTxBarrierMutex &&
         xSemaphoreTake(canTxBarrierMutex, portMAX_DELAY) == pdTRUE;
}

static void txBarrierUnlock(bool locked) {
  if (locked) xSemaphoreGive(canTxBarrierMutex);
}

static const char *pedalMapName(uint8_t v) {
  switch (v) { case 0: return "CHILL"; case 1: return "SPORT"; case 2: return "PERFORMANCE"; default: return "UNKNOWN"; }
}
static const char *alcStateName(uint8_t v) {
  switch (v) {
    case 0: return "DISABLED";
    case 1: return "NO LANES";
    case 2: return "SONICS INVALID";
    case 3: return "TP FOLLOW";
    case 4: return "EXITING HIGHWAY";
    case 5: return "VEHICLE SPEED";
    case 6: return "AVAILABLE LEFT";
    case 7: return "AVAILABLE RIGHT";
    case 8: return "AVAILABLE BOTH";
    case 9: return "IN PROGRESS LEFT";
    case 10: return "IN PROGRESS RIGHT";
    case 11: return "WAIT SIDE OBST LEFT";
    case 12: return "WAIT SIDE OBST RIGHT";
    case 13: return "WAIT FWD OBST LEFT";
    case 14: return "WAIT FWD OBST RIGHT";
    case 15: return "SIDE OBSTACLE LEFT";
    case 16: return "SIDE OBSTACLE RIGHT";
    case 17: return "POOR VIEW RANGE";
    case 18: return "LC HEALTH BAD";
    case 19: return "BLINKER OFF";
    case 20: return "OTHER ABORT";
    case 21: return "SOLID LANE";
    case 22: return "TTC LEFT";
    case 23: return "TTC+USS LEFT";
    case 24: return "TTC RIGHT";
    case 25: return "TTC+USS RIGHT";
    case 26: return "LANE TYPE LEFT";
    case 27: return "LANE TYPE RIGHT";
    case 28: return "WAIT HANDS ON";
    case 29: return "TIMEOUT";
    case 30: return "MISSION PLAN INVALID";
    case 31: return "SNA";
    default: return "UNKNOWN";
  }
}

// CAN B load-shedding / queue telemetry. v3.6d2 reserves a small amount of
// headroom in fresh real PARK and promotes R79 to absolute application-level
// priority as soon as remote Summon startup evidence becomes fresh.
static constexpr uint16_t TWAI_TX_QUEUE_LEN = 16;
static constexpr uint16_t TWAI_PARK_NON_R79_QUEUE_LIMIT = 14;
static constexpr uint16_t TWAI_SUMMON_NON_R79_QUEUE_LIMIT = 6;
static constexpr uint8_t  TWAI_RX_DRAIN_BUDGET = 64;
static constexpr uint32_t TWAI_QUEUE_TELEMETRY_PERIOD_MS = 50;

static volatile uint32_t twaiTxQueueNow = 0;
static volatile uint32_t twaiTxQueueMax = 0;
static volatile uint32_t twaiRxQueueNow = 0;
static volatile uint32_t twaiRxQueueMax = 0;

static volatile uint32_t twaiNonSummonShed = 0;
static volatile uint32_t twaiParkSoftShed = 0;
static volatile uint32_t twaiReadyShed = 0;
static volatile uint32_t twaiActiveShed = 0;

// Keep the browser independent from ESP-IDF enum ordering.
static const char* twaiStateName(int state) {
  switch (state) {
    case TWAI_STATE_STOPPED:    return "STOPPED";
    case TWAI_STATE_RUNNING:    return "RUNNING";
    case TWAI_STATE_BUS_OFF:    return "BUS OFF";
    case TWAI_STATE_RECOVERING: return "RECOVERING";
    default:                    return "UNKNOWN";
  }
}

static SummonRoutePure activeSummonRoute() {
  return summonRoutePure(activeVehicleProfile, activeVehicleTopology);
}

// stateMux must already be held when calling this helper. 0x118 is primary;
// 0x186 is a profile-gated fallback only after 0x118 becomes invalid/stale.
static SummonGearDecisionPure summonFreshGearDecisionLocked(uint32_t now) {
  const SummonRoutePure route = activeSummonRoute();
  const SummonGearObservationPure gear118 = {
      gear118State, gear118Ms, gear118State >= 0};
  const SummonGearObservationPure gear186 = {
      gear186State, gear186Ms, gear186State >= 0};
  return summonFreshGearPure(now, gear118, gear186,
                             route.valid && route.allow186Fallback,
                             SUMMON_GEAR_FRESH_MS);
}

// Publish decoded evidence, not authorization. Signal timestamps let the export
// distinguish a stale decoded value from a fresh one. state -> diagnostic is
// the only lock order; the ISR never calls back into application state.
static void p4PublishVehicleDiagnosticContext(uint32_t now) {
  portENTER_CRITICAL(&stateMux);
  P4TwaiVehicleContext context = {};
  context.publishedMs = now;
  const SummonGearDecisionPure gear = summonFreshGearDecisionLocked(now);
  context.gearValid = gear.valid;
  context.gearSource = gear.valid ? gear.source :
      gear118State >= 0 ? SUMMON_GEAR_118 :
      gear186State >= 0 ? SUMMON_GEAR_186 : SUMMON_GEAR_NONE;
  if (context.gearSource == SUMMON_GEAR_118) {
    context.gear = gear118Raw;
    context.gearObservedMs = gear118Ms;
  } else if (context.gearSource == SUMMON_GEAR_186) {
    context.gear = gear186Raw;
    context.gearObservedMs = gear186Ms;
  }
  context.apState = dasAutopilotState4;
  context.apValid = dasAutopilotStateValid;
  context.apObservedMs = lastDASStatusMillis;
  context.summonActive = gateSummoning;
  context.summonValid = acaValid && sprValid &&
      summonAgeFreshPure(now, lastAcaMillis, SUMMON_ACA_FRESH_MS) &&
      summonAgeFreshPure(now, lastSprMillis, SUMMON_SPR_FRESH_MS);
  if (acaValid && sprValid) {
    context.summonObservedMs = (uint32_t)(now - lastAcaMillis) >=
        (uint32_t)(now - lastSprMillis) ? lastAcaMillis : lastSprMillis;
  } else if (acaValid) context.summonObservedMs = lastAcaMillis;
  else if (sprValid) context.summonObservedMs = lastSprMillis;
  p4TwaiDiagPublishVehicleContext(&context);
  portEXIT_CRITICAL(&stateMux);
}

// stateMux must already be held. A fresh decoded 0x118 is primary; Standard
// 3/Y may use its validated 0x186 fallback only when 0x118 is stale.
static bool r79FreshGearRawLocked(uint32_t now, uint8_t &rawOut) {
  const SummonGearDecisionPure gear = summonFreshGearDecisionLocked(now);
  if (!gear.valid) return false;
  if (gear.source == SUMMON_GEAR_118) rawOut = gear118Raw;
  else if (gear.source == SUMMON_GEAR_186) rawOut = gear186Raw;
  else return false;
  return rawOut == TESLA_GEAR_P || rawOut == TESLA_GEAR_R ||
         rawOut == TESLA_GEAR_N || rawOut == TESLA_GEAR_D;
}

// Reuse an owned TX barrier; otherwise acquire it before cancellation. No CAN I/O.
// Fresh one-sided ACA/SPR evidence is used only to avoid entering manual
// suppression during the first moments of a remote Summon startup. It is not a
// confirmed Summon session and therefore never labels the dashboard SUMMON.
static bool r79RemoteStartupEvidenceLocked(uint32_t now) {
  const bool acaEvidence = acaValid && lastAca && lastAcaMillis != 0 &&
      summonAgeFreshPure(now, lastAcaMillis, SUMMON_ACA_FRESH_MS);
  const bool sprEvidence = sprValid && lastSprRaw != 0 && lastSprMillis != 0 &&
      summonAgeFreshPure(now, lastSprMillis, SUMMON_SPR_FRESH_MS);
  return acaEvidence || sprEvidence;
}

// stateMux must already be held. Priority never uses the v2.6 compatibility
// gateParked fallback; PARK_STANDBY requires a fresh decoded real gear source.
static uint8_t summonPriorityStateLocked(uint32_t now) {
  uint8_t gearRaw = TESLA_GEAR_INVALID;
  const bool gearValid = r79FreshGearRawLocked(now, gearRaw);
  return summonTxPriorityStatePure(
      gearValid, gearRaw, r79RemoteStartupEvidenceLocked(now), gateSummoning);
}

static uint8_t summonPriorityStateSnapshot(uint32_t now) {
  uint8_t state;
  portENTER_CRITICAL(&stateMux);
  state = summonPriorityStateLocked(now);
  portEXIT_CRITICAL(&stateMux);
  return state;
}

static const char* summonPriorityStateName(uint8_t state) {
  switch (state) {
    case SUMMON_PRIORITY_PARK_STANDBY: return "PARK_STANDBY";
    case SUMMON_PRIORITY_READY: return "SUMMON_READY";
    case SUMMON_PRIORITY_ACTIVE: return "SUMMON_ACTIVE";
    default: return "NORMAL";
  }
}

// stateMux is held. A missing/stale DAS observation never opens the opt-in gate.
static bool r79ApDasFreshLocked(uint32_t now) {
  return dasAutopilotStateValid &&
      (dasStateApActivePure(true, dasAutopilotState4) ||
       dasStateManualPure(true, dasAutopilotState4)) &&
      (uint32_t)(now - lastDASStatusMillis) <= R79_AP_DAS_FRESH_MS;
}

static R79ApGateDecisionPure r79ApGateDecisionLocked(uint32_t now) {
  return r79ApGateDecisionPure(
      r79ApGateConfig, r79ApGateSession, now, r79ApDasFreshLocked(now),
      dasStateApActivePure(dasAutopilotStateValid, dasAutopilotState4));
}

// Recovery eligibility is separate from Summon traffic priority. AP recovery
// requires fresh real DRIVE and fresh active DAS even when AP control is bypassed.
// This reserves bounded work only; final TX guards still authorize each attempt.
static bool r79RetryApAllowedLocked(uint32_t now) {
  uint8_t gear = TESLA_GEAR_INVALID;
  return r79FreshGearRawLocked(now, gear) && gear == TESLA_GEAR_D &&
      r79ApDasFreshLocked(now) &&
      dasStateApActivePure(dasAutopilotStateValid, dasAutopilotState4) &&
      r79ApGateDecisionLocked(now).allowed;
}

static void r79NativeRetryPermissionPublishLocked(uint32_t now) {
  const bool allowed = r79RetryApAllowedLocked(now);
  const uint32_t previousDeadline = __atomic_load_n(
      &r79NativeRetryDeadlineMs, __ATOMIC_ACQUIRE);
  // A fresh observation after an unobserved gap cannot revive an older slot.
  if (r79NativeRetryAllowed &&
      (!allowed || (int32_t)(now - previousDeadline) > 0))
    __atomic_add_fetch(&r79NativeRetryGeneration, 1u, __ATOMIC_ACQ_REL);
  if (allowed) {
    const SummonGearDecisionPure gear = summonFreshGearDecisionLocked(now);
    const uint32_t gearDeadline = gear.observedMs + SUMMON_GEAR_FRESH_MS;
    const uint32_t dasDeadline = lastDASStatusMillis + R79_AP_DAS_FRESH_MS;
    const uint32_t deadline = (int32_t)(gearDeadline - dasDeadline) < 0
        ? gearDeadline : dasDeadline;
    __atomic_store_n(&r79NativeRetryDeadlineMs, deadline, __ATOMIC_RELEASE);
  }
  r79NativeRetryAllowed = allowed;
}

// Capture additional authority only when recovery depends on AP, rather than
// the existing fresh-P/Summon policy. Native dispatch rechecks it independently.
static bool r79RetryGuardCapture(p4_twai_priority_guard_t &guard, uint32_t now,
                                  const uint32_t *expected = nullptr) {
  portENTER_CRITICAL(&stateMux);
  bool allowed = !expected &&
      summonPriorityAllowsR79FlushPure(summonPriorityStateLocked(now));
  if (!allowed) {
    r79NativeRetryPermissionPublishLocked(now);
    allowed = r79NativeRetryAllowed && (!expected || *expected ==
        __atomic_load_n(&r79NativeRetryGeneration, __ATOMIC_ACQUIRE));
    if (allowed) {
      guard.retry_generation = &r79NativeRetryGeneration;
      guard.expected_retry_generation = __atomic_load_n(
          &r79NativeRetryGeneration, __ATOMIC_ACQUIRE);
      guard.permission_deadline_ms = &r79NativeRetryDeadlineMs;
    }
  }
  portEXIT_CRITICAL(&stateMux);
  return allowed;
}

static bool r79RetryEligible(uint32_t now) {
  portENTER_CRITICAL(&stateMux);
  const uint8_t priority = summonPriorityStateLocked(now);
  const bool eligible = summonPriorityAllowsR79FlushPure(priority) ||
      r79RetryApAllowedLocked(now);
  portEXIT_CRITICAL(&stateMux);
  return eligible;
}

static void r79NativeApPermissionPublishLocked(uint32_t now) {
  const bool allowed = r79ApGateDecisionLocked(now).allowed;
  // Invalid/stale NON_AP does not necessarily change the AP session. Revoke
  // admitted work explicitly instead of allowing a refreshed timestamp to
  // revive a request across an invalid permission interval.
  if (r79ApGateConfig.enabled && !allowed && r79NativeApAllowed)
    __atomic_add_fetch(&r79ApGateGeneration, 1u, __ATOMIC_ACQ_REL);
  if (r79ApGateConfig.enabled && allowed)
    __atomic_store_n(&r79NativeApDeadlineMs,
        lastDASStatusMillis + R79_AP_DAS_FRESH_MS, __ATOMIC_RELEASE);
  r79NativeApAllowed = allowed;
}

static void r79ApGateObserveLocked(uint32_t now) {
  const bool wasActive = r79ApGateSession.active;
  const bool wasReleased = r79ApGateSession.released;
  r79ApGateObservePure(r79ApGateSession, r79ApGateConfig, now,
      r79ApDasFreshLocked(now),
      dasStateApActivePure(dasAutopilotStateValid, dasAutopilotState4));
  if (r79ApGateConfig.enabled &&
      (wasActive != r79ApGateSession.active ||
       (wasReleased && !r79ApGateSession.released)))
    __atomic_add_fetch(&r79ApGateGeneration, 1u, __ATOMIC_ACQ_REL);
  r79NativeApPermissionPublishLocked(now);
  r79NativeRetryPermissionPublishLocked(now);
}

static uint32_t r79ApGateGenerationSnapshot() {
  return __atomic_load_n(&r79ApGateGeneration, __ATOMIC_ACQUIRE);
}

static const char *r79ApGateReasonName(uint8_t reason) {
  switch (reason) {
    case R79_AP_GATE_BYPASS_PURE: return "BYPASS";
    case R79_AP_GATE_NON_AP_PURE: return "NON_AP";
    case R79_AP_GATE_BLOCKED_PURE: return "AP_BLOCKED";
    case R79_AP_GATE_WAITING_PURE: return "AP_WAIT";
    case R79_AP_GATE_READY_PURE: return "AP_READY";
    default: return "AP_UNKNOWN";
  }
}

static void updateR79ManualSuppressionLocked(
    uint32_t now, bool txBarrierAlreadyHeld) {
  uint8_t gearRaw = TESLA_GEAR_INVALID;
  const bool gearValid = r79FreshGearRawLocked(now, gearRaw);
  const bool dasValid = dasAutopilotStateValid;
  const bool apActive = dasStateApActivePure(dasValid, dasAutopilotState4);
  const bool manualState = dasStateManualPure(dasValid, dasAutopilotState4);
  if (apActive || gateSummoning || (gearValid && gearRaw == TESLA_GEAR_P))
    r79PostApOffHold = false;
  const bool remoteStartupEvidence = r79RemoteStartupEvidenceLocked(now);
  r79ApGateObserveLocked(now);
  r79ManualSuppressionUpdatePure(
      r79ManualSuppression,
      gearValid, gearRaw,
      dasValid, apActive, manualState,
      gateSummoning, remoteStartupEvidence);
  const bool authorizationOpen = r79TxDecisionPure(
      apActive, gateSummoning, r79ManualSuppression,
      r79ApGateConfig.allowManualDriving).txEnabled && !r79PostApOffHold;
  (void)txBarrierAlreadyHeld;
  // Revoke admitted R79 priority work when manual driving or AP exit closes authorization.
  if (!authorizationOpen && __atomic_load_n(
          &r79LastAuthorizationOpen, __ATOMIC_ACQUIRE))
    __atomic_add_fetch(&r79ApGateGeneration, 1u, __ATOMIC_ACQ_REL);
  __atomic_store_n(&r79LastAuthorizationOpen, authorizationOpen, __ATOMIC_RELEASE);
}

// Recompute the live Summon monitor state and R79 manual-suppression latch.
// v3.6d2 derives CAN-B transport priority separately from fresh real gear plus
// ACA/SPR evidence; the V2.6 compatibility PARK fallback is monitor/gate-only.
// stateMux must already be held.
static void refreshSummonDerivedStateLocked(
    uint32_t now, bool txBarrierAlreadyHeld) {
  SummonV26CompatStatePure compat = {
      gateParked, gateSummoning, lastAca, sprSeen, last280Millis};
  summonV26CompatTickPure(compat, now, PARKED_TIMEOUT_MS);
  gateParked = compat.parked;
  gateSummoning = compat.summoning;
  lastAca = compat.acaActive;
  sprSeen = compat.sprSeen;
  last280Millis = compat.last118Ms;

  const SummonGearDecisionPure gear = summonFreshGearDecisionLocked(now);
  summonGearSource = gear.valid ? gear.source : SUMMON_GEAR_NONE;
  summonGearObservedMs = gear.valid ? gear.observedMs : 0;
  if (summonGearLatchApplyDecisionPure(summonConfirmedGearLatch, gear))
    summonConfirmedGearTransitions++;

  updateR79ManualSuppressionLocked(now, txBarrierAlreadyHeld);
}

static R79RuntimeStatus r79RuntimeStatusSnapshot(uint32_t now) {
  R79RuntimeStatus out = {};
  out.state = R79_TX_STATE_ACTIVE;
  out.gearRaw = TESLA_GEAR_INVALID;

  bool stockValid = false;
  portENTER_CRITICAL(&r79LabMux);
  stockValid = r79LabStockValid;
  portEXIT_CRITICAL(&r79LabMux);

  bool apActive = false;
  bool allowManualDriving = false;
  R79ManualSuppressionPure manual = {};
  portENTER_CRITICAL(&stateMux);
  out.gearValid = r79FreshGearRawLocked(now, out.gearRaw);
  out.dasValid = dasAutopilotStateValid;
  out.dasState4 = dasAutopilotState4;
  out.summonSessionActive = gateSummoning;
  out.remoteStartupEvidence = r79RemoteStartupEvidenceLocked(now);
  manual = r79ManualSuppression;
  allowManualDriving = r79ApGateConfig.allowManualDriving;
  out.manualLatchActive = manual.active;
  out.postApOffHold = r79PostApOffHold;
  out.apGate = r79ApGateDecisionLocked(now);
  apActive = dasStateApActivePure(out.dasValid, out.dasState4);
  portEXIT_CRITICAL(&stateMux);

  out.decision = r79TxDecisionPure(apActive, out.summonSessionActive, manual, allowManualDriving);
  out.decision.txEnabled = out.decision.txEnabled && !out.postApOffHold;

  if (canTxAdministrativeHold) out.state = R79_TX_STATE_ADMIN_HOLD;
  else if (!twaiReady) out.state = R79_TX_STATE_CAN_OFFLINE;
  else if (!stockValid) out.state = R79_TX_STATE_WAIT_TEMPLATE;
  else if (!out.decision.txEnabled) out.state = R79_TX_STATE_SUSPENDED;
  else if (!out.apGate.allowed) {
    out.state = out.apGate.reason == R79_AP_GATE_BLOCKED_PURE
        ? R79_TX_STATE_AP_BLOCKED
        : out.apGate.reason == R79_AP_GATE_WAITING_PURE
            ? R79_TX_STATE_AP_WAIT : R79_TX_STATE_AP_UNKNOWN;
  }
  else out.state = R79_TX_STATE_ACTIVE;
  return out;
}

static void refreshSummonState() {
  const uint32_t now = (uint32_t)millis();
  const bool countryBarrierLocked = txBarrierLock();
  portENTER_CRITICAL(&stateMux);
  refreshSummonDerivedStateLocked(now, countryBarrierLocked);
  portEXIT_CRITICAL(&stateMux);
  txBarrierUnlock(countryBarrierLocked);
}

// Due R79 service must not block before reaching its own bounded admission.
// On contention, preserve pending work and try again at the next RX slice.
// No state update or transmission may cross a failed authorization refresh.
static bool r79ServiceStateRefreshTry() {
  if (!canTxBarrierMutex || xSemaphoreTake(canTxBarrierMutex, 0) != pdTRUE)
    return false;
  portENTER_CRITICAL(&stateMux);
  refreshSummonDerivedStateLocked((uint32_t)millis(), true);
  portEXIT_CRITICAL(&stateMux);
  xSemaphoreGive(canTxBarrierMutex);
  return true;
}

static bool summonLoadSheddingActive() {
  const uint8_t priority = summonPriorityStateSnapshot((uint32_t)millis());
  return priority == SUMMON_PRIORITY_READY || priority == SUMMON_PRIORITY_ACTIVE;
}

static bool twaiReadQueueStatus(twai_status_info_t *out = nullptr) {
  twai_status_info_t st = {};
  if (twai_get_status_info_v2(p4CanHandleB(), &st) != ESP_OK) return false;
  twaiTxQueueNow = st.msgs_to_tx;
  twaiRxQueueNow = st.msgs_to_rx;
  if (st.msgs_to_tx > twaiTxQueueMax) twaiTxQueueMax = st.msgs_to_tx;
  if (st.msgs_to_rx > twaiRxQueueMax) twaiRxQueueMax = st.msgs_to_rx;
  if (out) *out = st;
  return true;
}

// Non-R79 CAN-B traffic is admitted by explicit transport priority. NORMAL is
// unchanged. Fresh real PARK softly reserves two of the 16 TWAI queue slots.
// READY and ACTIVE preserve the stronger historical six-frame ceiling so R79
// can be enqueued before and throughout remote motion.
static bool twaiNonSummonAdmissionOpen() {
  const uint8_t priority = summonPriorityStateSnapshot((uint32_t)millis());
  if (priority == SUMMON_PRIORITY_NORMAL) return true;

  twai_status_info_t st = {};
  if (!twaiReadQueueStatus(&st)) return false;
  if (summonPriorityNonR79AdmissionPure(
          priority, st.msgs_to_tx, TWAI_PARK_NON_R79_QUEUE_LIMIT,
          TWAI_SUMMON_NON_R79_QUEUE_LIMIT))
    return true;

  twaiNonSummonShed++;
  if (priority == SUMMON_PRIORITY_PARK_STANDBY) twaiParkSoftShed++;
  else if (priority == SUMMON_PRIORITY_READY) twaiReadyShed++;
  else if (priority == SUMMON_PRIORITY_ACTIVE) twaiActiveShed++;
  return false;
}

// 0x334 UI_powertrainControl overlay shared by LAB/S3XY PedalMap and AP Drive
// Profile. YL routes 0x334 on VH/CAN B; Standard Model 3/Y Body+Chassis routes
// the Body 0x334 copy on CAN A. Party+Chassis has no supported 0x334 path.
static portMUX_TYPE pedalMapMux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool pedalMapStockValid = false;
static volatile uint8_t pedalMapStockRaw = 0xFF;
static volatile uint32_t pedalMapStockMs = 0;
static uint8_t pedalMapStockData[8] = {};
static volatile bool pedalMapStockDataValid = false;
static PedalMapSessionPure pedalMapSession = pedalMapSessionInitialPure();
static volatile uint32_t pedalMapTxOk = 0, pedalMapTxFail = 0, pedalMapBlocked = 0, pedalMapStockAccepted = 0;
static volatile uint32_t pedalMapImmediateTxOk = 0, pedalMapImmediateTxFail = 0;
static volatile uint32_t pedalMapFollowTxOk = 0, pedalMapFollowTxFail = 0;
static constexpr uint32_t PEDAL_MAP_STOCK_FRESH_MS = 1500;

// AP Drive Profile overlays UI_powertrainControl 0x334 while AUTOSTEER/NOA is
// active. YL/VH STANDARD=20 and REDUCED=10 are real-car validated. Standard
// Model 3/Y Body+Chassis uses the same supported byte[2] mapping. The production
// selector exposes STANDARD=20, REDUCED=10, and MINIMAL=1.
static volatile bool apDriveProfileEnabled = false;
static volatile uint8_t apDriveProfileRegenRaw = AP_DRIVE_REGEN_REDUCED_RAW;
static volatile uint32_t apDriveProfileTxOk = 0;
static volatile uint32_t apDriveProfileTxFail = 0;

static bool apDriveProfileGateOpen() {
  if (!activeProfileApDriveProfileSupported()) return false;
  bool enabled, valid;
  uint8_t state4;
  portENTER_CRITICAL(&stateMux);
  enabled = apDriveProfileEnabled;
  valid = dasAutopilotStateValid;
  state4 = dasAutopilotState4;
  portEXIT_CRITICAL(&stateMux);
  // AUTOSTEER nominal/restricted + NOA only. FSD state 6 is intentionally not
  // included because the requested profile is for AUTOSTEER/NOA.
  return enabled && valid && (state4 == 3 || state4 == 4 || state4 == 5);
}

// Unknown after CAN A recovery is not confirmed manual mode. Manual-only pedal
// map TX therefore requires a valid latched Party 0x399 state that explicitly
// reports manual driving; no arbitrary age timeout is applied.
static bool manualDrivingGateOpen(uint32_t now) {
  (void)now;
  uint8_t state4;
  bool valid;
  portENTER_CRITICAL(&stateMux);
  state4 = dasAutopilotState4;
  valid = dasAutopilotStateValid;
  portEXIT_CRITICAL(&stateMux);
  return dasStateManualPure(valid, state4);
}

static uint8_t ui334Checksum(const uint8_t *data) {
  return teslaAdditiveChecksumPure(0x334u, data);
}


// Mode changes get one best-effort immediate 0x334 TX from the newest real
// stock template, then the existing stock-follow overlay remains authoritative.
// The immediate path never bypasses CAN recovery, AP ownership or Summon gates.
static bool pedalMapTransmitImmediateFromCache(uint8_t targetRaw) {
  if (!activeProfilePedalMapSupported() || !pedalMapRawSelectablePure(targetRaw)) return false;
  const uint32_t now = (uint32_t)millis();
  uint8_t stockData[8] = {};
  bool valid; uint32_t stockMs;
  portENTER_CRITICAL(&pedalMapMux);
  valid = pedalMapStockDataValid && pedalMapStockValid;
  stockMs = pedalMapStockMs;
  if (valid) memcpy(stockData, pedalMapStockData, sizeof(stockData));
  portEXIT_CRITICAL(&pedalMapMux);

  if (!valid || stockMs == 0 || (uint32_t)(now - stockMs) > PEDAL_MAP_STOCK_FRESH_MS ||
      apDriveProfileGateOpen() || summonLoadSheddingActive() ||
      (targetRaw != PEDAL_MAP_RAW_STOCK && !manualDrivingGateOpen(now))) {
    portENTER_CRITICAL(&pedalMapMux); pedalMapBlocked++; portEXIT_CRITICAL(&pedalMapMux);
    return false;
  }

  if (targetRaw != PEDAL_MAP_RAW_STOCK) writeBitsLE(stockData, 5, 2, targetRaw);
  uint8_t ctr = (uint8_t)readBitsLE(stockData, 52, 4);
  ctr = (uint8_t)((ctr + 1) & 0x0F);
  writeBitsLE(stockData, 52, 4, ctr);
  stockData[7] = 0;
  stockData[7] = ui334Checksum(stockData);
  const uint32_t txEpoch = canTxEpochSnapshot();

  bool ok = false;
  {
    struct CanFrame out = {};
    out.can_id = UI_POWERTRAIN_ID;
    out.can_dlc = 8;
    memcpy(out.data, stockData, sizeof(stockData));
    esp_err_t nativeAErr = ESP_FAIL;
    const bool attempted = canTxNativeASend(&out, txEpoch, nativeAErr, nullptr);
    ok = attempted && nativeAErr == ESP_OK;
    portENTER_CRITICAL(&pedalMapMux);
    if (ok) { nativeATxOk++; nativeATxFailConsecutive = 0; }
    else { nativeATxFail++; if (nativeATxFailConsecutive < 255) nativeATxFailConsecutive++; }
    portEXIT_CRITICAL(&pedalMapMux);
  }

  portENTER_CRITICAL(&pedalMapMux);
  if (ok) { pedalMapTxOk++; pedalMapImmediateTxOk++; }
  else { pedalMapTxFail++; pedalMapImmediateTxFail++; }
  portEXIT_CRITICAL(&pedalMapMux);
  return ok;
}

static bool requestPedalMapMode(uint8_t targetRaw, const char *sourceLabel) {
  if (!pedalMapRawSelectablePure(targetRaw)) return false;

  // STOCK is always an immediate volatile-session release. It deliberately
  // bypasses the manual/AP gate because releasing an override is always safe.
  if (targetRaw == PEDAL_MAP_RAW_STOCK) {
    bool wasActive = false;
    portENTER_CRITICAL(&pedalMapMux);
    wasActive = pedalMapSession.active;
    pedalMapSessionClearPure(pedalMapSession);
    portEXIT_CRITICAL(&pedalMapMux);
    if (wasActive) {
      String m = String(sourceLabel ? sourceLabel : "PedalMap") + " target: STOCK";
      s3xyLogPush(S3XY_LOG_INFO, m.c_str());
    }
    (void)pedalMapTransmitImmediateFromCache(PEDAL_MAP_RAW_STOCK);
    return true;
  }

  if (!activeProfilePedalMapSupported()) {
    portENTER_CRITICAL(&pedalMapMux); pedalMapBlocked++; portEXIT_CRITICAL(&pedalMapMux);
    s3xyLogPush(S3XY_LOG_INFO, "Acceleration mode unavailable for current vehicle profile");
    return false;
  }

  const uint32_t now = (uint32_t)millis();
  const uint32_t txEpoch = canTxEpochSnapshot();
  bool valid; uint8_t stock; uint32_t age;
  portENTER_CRITICAL(&pedalMapMux);
  valid = pedalMapStockValid;
  stock = pedalMapStockRaw;
  age = pedalMapStockMs ? now - pedalMapStockMs : UINT32_MAX;
  portEXIT_CRITICAL(&pedalMapMux);

  if (!valid || stock > PEDAL_MAP_RAW_PERFORMANCE || age > PEDAL_MAP_STOCK_FRESH_MS ||
      !manualDrivingGateOpen(now) || summonLoadSheddingActive()) {
    portENTER_CRITICAL(&pedalMapMux); pedalMapBlocked++; portEXIT_CRITICAL(&pedalMapMux);
    s3xyLogPush(S3XY_LOG_INFO, "Acceleration mode blocked: 0x334 stale/AP/Summon");
    return false;
  }
  if (!canTxBarrierMutex || xSemaphoreTake(canTxBarrierMutex, 0) != pdTRUE) {
    portENTER_CRITICAL(&pedalMapMux); pedalMapBlocked++; portEXIT_CRITICAL(&pedalMapMux);
    return false;
  }
  if (!canTxBarrierAllowsPure(canTxBarrierState, txEpoch)) {
    xSemaphoreGive(canTxBarrierMutex);
    portENTER_CRITICAL(&pedalMapMux); pedalMapBlocked++; portEXIT_CRITICAL(&pedalMapMux);
    return false;
  }

  bool accepted;
  portENTER_CRITICAL(&pedalMapMux);
  accepted = pedalMapSessionSetTargetPure(pedalMapSession, stock, targetRaw);
  portEXIT_CRITICAL(&pedalMapMux);
  xSemaphoreGive(canTxBarrierMutex);
  if (!accepted) return false;

  (void)pedalMapTransmitImmediateFromCache(targetRaw);
  String m = String(sourceLabel ? sourceLabel : "PedalMap") + " target: " + pedalMapName(targetRaw);
  s3xyLogPush(S3XY_LOG_INFO, m.c_str());
  return true;
}

static void requestPedalMapToggleFromButton() {
  bool valid; uint8_t stock; PedalMapSessionPure session;
  portENTER_CRITICAL(&pedalMapMux);
  valid = pedalMapStockValid;
  stock = pedalMapStockRaw;
  session = pedalMapSession;
  portEXIT_CRITICAL(&pedalMapMux);
  if (!valid) {
    portENTER_CRITICAL(&pedalMapMux); pedalMapBlocked++; portEXIT_CRITICAL(&pedalMapMux);
    s3xyLogPush(S3XY_LOG_INFO, "Acceleration toggle blocked: no 0x334 stock frame");
    return;
  }
  const uint8_t next = pedalMapToggleTargetPure(session, stock); // CHILL <-> SPORT; PERFORMANCE -> CHILL
  requestPedalMapMode(next, "Acceleration toggle");
}

static void requestPedalMapPerformanceFromButton() {
  requestPedalMapMode(PEDAL_MAP_RAW_PERFORMANCE, "Performance mode");
}

static void pedalMapClearSessionOnParkTransition(int previousGearState, int currentGearState) {
  if (!pedalMapEnteredParkPure(previousGearState, currentGearState)) return;
  bool wasActive = false;
  portENTER_CRITICAL(&pedalMapMux);
  wasActive = pedalMapSession.active;
  pedalMapSessionOnGearTransitionPure(pedalMapSession, previousGearState, currentGearState);
  portEXIT_CRITICAL(&pedalMapMux);
  if (wasActive) s3xyLogPush(S3XY_LOG_INFO, "PedalMap session cleared: entered PARK -> STOCK");
}

static bool pedalMapObserveAndPrepare(const uint8_t *srcData, uint8_t dlc, uint8_t outData[8],
                                     uint32_t &txEpoch, bool requireTwaiAdmission,
                                     bool &apDriveProfileOut) {
  apDriveProfileOut = false;
  if (!srcData || dlc != 8 || !outData) return false;
  const uint32_t now=(uint32_t)millis();
  const uint8_t stock=(uint8_t)readBitsLE(srcData,5,2);
  const bool apDriveProfile = apDriveProfileGateOpen();
  bool active; uint8_t target;
  portENTER_CRITICAL(&pedalMapMux);
  pedalMapStockValid=true; pedalMapStockRaw=stock; pedalMapStockMs=now;
  memcpy(pedalMapStockData, srcData, 8);
  pedalMapStockDataValid=true;
  pedalMapSessionObserveStockPure(pedalMapSession, stock);
  active=pedalMapSession.active; target=pedalMapSession.targetRaw;
  portEXIT_CRITICAL(&pedalMapMux);

  if (apDriveProfile) {
    uint8_t apRegen;
    portENTER_CRITICAL(&stateMux);
    apRegen = apDriveProfileRegenRaw;
    portEXIT_CRITICAL(&stateMux);
    if (!apDriveRegenRawSelectablePure(apRegen)) apRegen = AP_DRIVE_REGEN_REDUCED_RAW;
    // AP profile owns outgoing 0x334: CHILL/Comfort raw 0 plus the selected
    // regen byte[2] target on the supported 0x334 route.
    if (stock == 0 && srcData[2] == apRegen) return false;
    txEpoch=canTxEpochSnapshot();
    if (requireTwaiAdmission && !twaiNonSummonAdmissionOpen()) {
      portENTER_CRITICAL(&pedalMapMux); pedalMapBlocked++; portEXIT_CRITICAL(&pedalMapMux);
      return false;
    }
    memcpy(outData, srcData, 8);
    writeBitsLE(outData,5,2,0);
    outData[2]=apRegen;
    uint8_t ctr=(uint8_t)readBitsLE(outData,52,4);
    ctr=(uint8_t)((ctr+1)&0x0F);
    writeBitsLE(outData,52,4,ctr);
    outData[7]=0;
    outData[7]=ui334Checksum(outData);
    apDriveProfileOut = true;
    return true;
  }

  if (!active || stock==target) return false;

  txEpoch=canTxEpochSnapshot();
  // Re-read volatile session ownership after the epoch snapshot. AP Drive
  // Profile may temporarily supersede the output, but does not erase session.
  portENTER_CRITICAL(&pedalMapMux);
  active=pedalMapSession.active; target=pedalMapSession.targetRaw;
  portEXIT_CRITICAL(&pedalMapMux);
  if (!active || stock==target) return false;
  if (!manualDrivingGateOpen(now) || summonLoadSheddingActive() ||
      (requireTwaiAdmission && !twaiNonSummonAdmissionOpen())) {
    portENTER_CRITICAL(&pedalMapMux); pedalMapBlocked++; portEXIT_CRITICAL(&pedalMapMux);
    return false;
  }

  memcpy(outData, srcData, 8);
  writeBitsLE(outData,5,2,target);
  uint8_t ctr=(uint8_t)readBitsLE(outData,52,4);
  ctr=(uint8_t)((ctr+1)&0x0F);
  writeBitsLE(outData,52,4,ctr);
  outData[7]=0;
  outData[7]=ui334Checksum(outData);
  return true;
}

// Model Y L: 0x334 is on VH / CAN B (TWAI).
static void handlePedalMap334OnCanA(const struct CanFrame &src) {
  if ((src.can_id & 0xC0000000UL) != 0 || src.can_dlc != 8) return;
  uint8_t outData[8] = {};
  uint32_t txEpoch = 0;
  bool apDriveProfileTx = false;
  if(!pedalMapObserveAndPrepare(src.data, src.can_dlc, outData, txEpoch, false, apDriveProfileTx))return;
  struct CanFrame out = {};
  out.can_id = UI_POWERTRAIN_ID;
  out.can_dlc = 8;
  memcpy(out.data,outData,8);
  esp_err_t nativeAErr=ESP_FAIL;
  const bool attempted=canTxNativeASend(&out,txEpoch,nativeAErr,nullptr);
  portENTER_CRITICAL(&pedalMapMux);
  if(attempted && nativeAErr==ESP_OK) {
    pedalMapTxOk++;
    pedalMapFollowTxOk++;
    if (apDriveProfileTx) apDriveProfileTxOk++;
    nativeATxOk++; nativeATxFailConsecutive=0;
  } else {
    pedalMapTxFail++;
    pedalMapFollowTxFail++;
    if (apDriveProfileTx) apDriveProfileTxFail++;
    nativeATxFail++; if(nativeATxFailConsecutive<255)nativeATxFailConsecutive++;
  }
  portEXIT_CRITICAL(&pedalMapMux);
}

static String pedalMapStatsJson(){
  const uint32_t now=(uint32_t)millis();
  bool valid,active;
  uint8_t stock,target,origin;
  uint32_t ms,ok,fail,blocked,accepted,apOk,apFail,imOk,imFail,followOk,followFail;
  portENTER_CRITICAL(&pedalMapMux);
  valid=pedalMapStockValid; active=pedalMapSession.active; stock=pedalMapStockRaw;
  target=pedalMapSession.targetRaw; origin=pedalMapSession.originRaw; ms=pedalMapStockMs;
  ok=pedalMapTxOk; fail=pedalMapTxFail; blocked=pedalMapBlocked; accepted=pedalMapStockAccepted;
  apOk=apDriveProfileTxOk; apFail=apDriveProfileTxFail;
  imOk=pedalMapImmediateTxOk; imFail=pedalMapImmediateTxFail;
  followOk=pedalMapFollowTxOk; followFail=pedalMapFollowTxFail;
  portEXIT_CRITICAL(&pedalMapMux);
  bool apEnabled, apActive; uint8_t apRegen;
  portENTER_CRITICAL(&stateMux);
  apEnabled=apDriveProfileEnabled; apRegen=apDriveProfileRegenRaw;
  portEXIT_CRITICAL(&stateMux);
  apActive=apDriveProfileGateOpen();

  String j;
  j.reserve(720);
  JsonWriterArduino jw(j);
  jw.boolean("valid", valid);
  jw.u32("stockRaw", stock);
  jw.string("stockName", valid ? pedalMapName(stock) : "NO DATA");
  jw.u32("ageMs", ms ? now - ms : 999999UL);
  jw.boolean("overrideActive", active);
  jw.u32("targetRaw", target);
  jw.string("targetName", active ? pedalMapName(target) : "STOCK");
  jw.u32("originRaw", origin);
  jw.u32("txOk", ok);
  jw.u32("txFail", fail);
  jw.u32("immediateTxOk", imOk);
  jw.u32("immediateTxFail", imFail);
  jw.u32("followTxOk", followOk);
  jw.u32("followTxFail", followFail);
  jw.u32("blocked", blocked);
  jw.u32("stockAccepted", accepted);
  jw.boolean("apDriveProfileEnabled", apEnabled);
  jw.boolean("apDriveProfileActive", apActive);
  jw.u32("apDriveProfileRegenRaw", apRegen);
  jw.string("apDriveProfileRegenName", apDriveRegenNamePure(apRegen));
  jw.u32("apDriveProfileTxOk", apOk);
  jw.u32("apDriveProfileTxFail", apFail);
  jw.finish();
  return j;
}



static inline uint32_t readBitsLE(const uint8_t *data, int startBit, int len) {
  uint32_t val = 0;
  for (int i = 0; i < len; i++) {
    int totalBit = startBit + i;
    int byteIdx = totalBit / 8;
    int bitIdx = totalBit % 8;
    if ((data[byteIdx] >> bitIdx) & 0x01) val |= (1UL << i);
  }
  return val;
}

static inline void writeBitsLE(uint8_t *data, int startBit, int len, uint32_t value) {
  for (int i = 0; i < len; i++) {
    setBit(data, startBit + i, ((value >> i) & 0x01U) != 0);
  }
}


// SCCM_leftStalk (0x249) checksum model shared by YL and Standard 3/Y stalk vehicles.
static inline uint8_t leftStalkChecksum(const uint8_t frame[4], uint8_t counter) { return leftStalkChecksumPure(frame, counter); }

static inline uint8_t dirToTurn(uint8_t dir) {
  if (dir == 1) return STALK_DOWN_1;
  if (dir == 2) return STALK_UP_1;
  return STALK_IDLE;
}

static inline uint8_t turnToDir(uint8_t turn) {
  if (turn == STALK_DOWN_1 || turn == STALK_DOWN_2) return 1;
  if (turn == STALK_UP_1 || turn == STALK_UP_2) return 2;
  return 0;
}

// Direct S3XY button 0x249 stalk pulse (2024 Model Y BODY CAN A only).
static bool blinkerLegacyStartLocked(uint8_t dir, uint8_t source, uint32_t now) {
  const uint8_t turn = source == BLINKER_TX_SOURCE_S3XY_AP_PURE ? blinkerApTurnPure(dir) : dirToTurn(dir);
  if (turn == STALK_IDLE || !blinkerDirectSourcePure(source)) return false;
  oneShotTurn = turn;
  oneShotSource = source;
  oneShotDirect = true;
  oneShotReleaseAt = 0;
  oneShotUntil = now + BLINKA_PULSE_MS;
  activeTurn = turn;
  return true;
}

static void handle249OnCanA(const uint8_t *data, uint8_t dlc) {
  const uint8_t safeDlc = dlc > 8 ? 8 : dlc;
  portENTER_CRITICAL(&blinkAMux);
  realDlc = safeDlc;
  memset(realRaw249, 0, sizeof(realRaw249));
  if (safeDlc) memcpy(realRaw249, data, safeDlc);
  portEXIT_CRITICAL(&blinkAMux);
  if (dlc < 3) return;
  const uint8_t cnt = data[1] & 0x0F;
  const uint8_t turn = data[2] & 0x0F;
  const uint8_t ck = data[0];
  const bool checksumComparable = dlc >= 4;
  const uint8_t predicted = checksumComparable ? leftStalkChecksum(data, cnt) : 0;
  portENTER_CRITICAL(&blinkAMux);
  rx249++;
  realCounter = cnt;
  realTurn = turn;
  realCksum = ck;
  cksumSelfTest = checksumComparable && (predicted == ck);
  seen249 = true;
  if (activeTurn == STALK_IDLE) blinkACounter = cnt;
  portEXIT_CRITICAL(&blinkAMux);
}

static bool stalkFrameSnapshot(uint8_t &counter, uint8_t stockTemplate[4]) {
  bool haveStockTemplate = false;
  portENTER_CRITICAL(&blinkAMux);
  counter = (blinkACounter + 1u) & 0x0Fu;
  blinkACounter = counter;
  haveStockTemplate = seen249 && realDlc >= 4u;
  if (haveStockTemplate) memcpy(stockTemplate, realRaw249, 4u);
  portEXIT_CRITICAL(&blinkAMux);
  return haveStockTemplate;
}

static void sendStalkFrameCanA(uint8_t turn, uint32_t txEpoch, bool directUser) {
  (void)directUser;
  uint8_t cnt;
  uint8_t stockTemplate[4] = {0};
  if (!stalkFrameSnapshot(cnt, stockTemplate)) {
    portENTER_CRITICAL(&blinkAMux);
    blkATxFail++;
    portEXIT_CRITICAL(&blinkAMux);
    return;
  }
  struct CanFrame out = {};
  out.can_id = LEFTSTALK_ID;
  out.can_dlc = 4;
  (void)stalkFramePreparePure(stockTemplate, sizeof(stockTemplate), cnt, turn, out.data);
  esp_err_t nativeAErr = ESP_FAIL;
  const bool attempted = canTxNativeASendTagged(&out, txEpoch, CAN_TX_TRACE_SOURCE_S3XY_BUTTON, nativeAErr, nullptr);
  const bool ok = attempted && nativeAErr == ESP_OK;
  portENTER_CRITICAL(&blinkAMux);
  if (ok) {
    blkATxOk++;
    nativeATxOk++;
    nativeATxFailConsecutive = 0;
  } else {
    blkATxFail++;
    nativeATxFail++;
    if (nativeATxFailConsecutive < 255u) nativeATxFailConsecutive++;
  }
  portEXIT_CRITICAL(&blinkAMux);
}

// TSL9 input assistance is timer-owned like v8.2. Accepted stock MUX1 frames
// update a short-lived template only; generated +1,0,-1,0 steps are serviced
// independently at 100 ms cadence. This prevents stock RX cadence from
// stretching the sequence and removes all ordinary/background scrolling.
static portMUX_TYPE tsl9InputMux = portMUX_INITIALIZER_UNLOCKED;
static Tsl9InputSchedulerPure tsl9InputScheduler = {};
static struct CanFrame tsl9InputCanATemplate = {};
static twai_message_t tsl9InputCanBTemplate = {};
static volatile bool tsl9InputCanATemplateValid = false;
static volatile bool tsl9InputCanBTemplateValid = false;
static volatile uint32_t tsl9InputCanATemplateMs = 0;
static volatile uint32_t tsl9InputCanBTemplateMs = 0;
static volatile uint32_t tsl9InputMux1Rx = 0;
static volatile uint32_t tsl9InputTxOk = 0;
static volatile uint32_t tsl9InputTxFail = 0;
static volatile uint32_t tsl9InputCleanupTx = 0;

static void tsl9InputHardResetAfterQuiesce(bool resetCounters) {
  portENTER_CRITICAL(&tsl9InputMux);
  tsl9InputScheduler = {};
  tsl9InputCanATemplate = {};
  tsl9InputCanBTemplate = {};
  tsl9InputCanATemplateValid = false;
  tsl9InputCanBTemplateValid = false;
  tsl9InputCanATemplateMs = 0;
  tsl9InputCanBTemplateMs = 0;
  if (resetCounters) {
    tsl9InputMux1Rx = 0;
    tsl9InputTxOk = 0;
    tsl9InputTxFail = 0;
    tsl9InputCleanupTx = 0;
  }
  portEXIT_CRITICAL(&tsl9InputMux);
}

static void tsl9InputRequestCancel(Tsl9InputFailurePure reason,
                                   bool invalidateTemplates) {
  portENTER_CRITICAL(&tsl9InputMux);
  (void)tsl9InputScheduler.forceCancel(reason, (uint32_t)millis());
  if (invalidateTemplates) {
    tsl9InputCanATemplateValid = false;
    tsl9InputCanBTemplateValid = false;
    tsl9InputCanATemplateMs = 0u;
    tsl9InputCanBTemplateMs = 0u;
  }
  portEXIT_CRITICAL(&tsl9InputMux);
}

static void tsl9InputResetCounters() {
  portENTER_CRITICAL(&tsl9InputMux);
  tsl9InputScheduler.resetCounters();
  tsl9InputMux1Rx = 0u;
  tsl9InputTxOk = 0u;
  tsl9InputTxFail = 0u;
  tsl9InputCleanupTx = 0u;
  portEXIT_CRITICAL(&tsl9InputMux);
}

template <typename Frame>
static void tsl9InputObserveRoute(const Frame &incoming, Frame &cached,
                                  volatile bool &valid, volatile uint32_t &lastMs) {
  const uint32_t now = (uint32_t)millis();
  const int8_t left = tsl9InputDecodeSignedSixBitPure(incoming.data[2]);
  const int8_t right = tsl9InputDecodeSignedSixBitPure(incoming.data[3]);
  portENTER_CRITICAL(&tsl9InputMux);
  cached = incoming;
  valid = true;
  lastMs = now;
  tsl9InputMux1Rx++;
  tsl9InputScheduler.observeManualTicks(left, right, now);
  portEXIT_CRITICAL(&tsl9InputMux);
}

static void tsl9InputObserveCanA(const struct CanFrame &incoming) {
  if (!activeProfileTsl9InputOnBodyCanA() || incoming.can_dlc < 8 ||
      tsl9InputMuxPure(incoming.data) != TSL9_INPUT_MUX1_PURE) return;
  tsl9InputObserveRoute(incoming, tsl9InputCanATemplate,
      tsl9InputCanATemplateValid, tsl9InputCanATemplateMs);
}

static void tsl9InputObserveCanB(const twai_message_t &incoming) {
  if (activeProfileTsl9InputOnBodyCanA() ||
      !activeProfileTsl9InputSupported() || incoming.data_length_code < 8 ||
      tsl9InputMuxPure(incoming.data) != TSL9_INPUT_MUX1_PURE) return;
  tsl9InputObserveRoute(incoming, tsl9InputCanBTemplate,
      tsl9InputCanBTemplateValid, tsl9InputCanBTemplateMs);
}

static Tsl9InputInputsPure tsl9InputInputsSnapshot(uint32_t now,
                                                   bool onBodyCanA) {
  Tsl9InputInputsPure in = {};
  bool apActive;
  portENTER_CRITICAL(&stateMux);
  apActive = dasStateApActivePure(dasAutopilotStateValid, dasAutopilotState4);
  portEXIT_CRITICAL(&stateMux);
  bool scrollWarningActive;
  bool visualWarningActive;
  portENTER_CRITICAL(&nagCtxMux);
  scrollWarningActive = nagCtx.scrollWarningActive;
  visualWarningActive = nagCtx.visualWarningActive;
  portEXIT_CRITICAL(&nagCtxMux);
  bool nagEnabled;
  uint8_t method;
  uint8_t tsl9Mode;
  portENTER_CRITICAL(&nagCfgMux);
  nagEnabled = nagCfg.enabled;
  method = nagMethodSanitizePure(nagCfg.method);
  tsl9Mode = tsl9InputModeSanitizePure(nagCfg.tsl9InputMode);
  portEXIT_CRITICAL(&nagCfgMux);

  bool torqueRightEnabled;
  bool tsl9RightPeriodicEnabled;
  uint16_t torqueInterval;
  uint16_t tsl9Interval;
  uint8_t torquePattern;
  portENTER_CRITICAL(&nagRightScrollMux);
  torqueRightEnabled = nagTorqueRightScrollEnabled;
  torqueInterval = nagTorqueRightScrollIntervalSeconds;
  torquePattern = nagRightScrollPatternSanitize(nagTorqueRightScrollPattern);
  tsl9RightPeriodicEnabled = nagTsl9RightPeriodicEnabled;
  tsl9Interval = nagTsl9RightPeriodicIntervalSeconds;
  portEXIT_CRITICAL(&nagRightScrollMux);

  const bool torqueSelected = nagEnabled &&
      method == NAG_METHOD_TORQUE_PURE && torqueRightEnabled;
  const bool tsl9Selected = nagEnabled && method == NAG_METHOD_TSL9_PURE;
  const bool routeMatches = activeProfileTsl9InputSupported() &&
      activeProfileTsl9InputOnBodyCanA() == onBodyCanA;
  in.nowMs = now;
  in.enabled = routeMatches && (torqueSelected || tsl9Selected) && apActive;
  in.warningActive = in.enabled && (torqueSelected
      ? visualWarningActive : scrollWarningActive);
  in.txAllowed = !canTxAdministrativeHold &&
      (onBodyCanA ? nativeAReady : twaiReady);
  in.mode = torqueSelected ? TSL9_INPUT_MODE_RIGHT_SPEED_PURE : tsl9Mode;
  in.randomValue = 0u;
  in.periodicIntervalSeconds = torqueSelected
      ? torqueInterval
      : (tsl9Selected && tsl9Mode == TSL9_INPUT_MODE_RIGHT_SPEED_PURE &&
                 tsl9RightPeriodicEnabled
             ? tsl9Interval : 0u);
  in.sequencePattern = torqueSelected
      ? (torquePattern == NAG_RIGHT_SCROLL_PATTERN_PAIR
             ? TSL9_INPUT_PATTERN_PAIR_PURE
             : TSL9_INPUT_PATTERN_FOUR_STEP_PURE)
      : TSL9_INPUT_PATTERN_FOUR_STEP_PURE;
  in.warningEdgeOnly = torqueSelected;
  return in;
}

static bool tsl9InputSendCanA(const struct CanFrame &stock,
                              const Tsl9InputCommandPure &command) {
  struct CanFrame out = stock;
  tsl9InputApplyCommandPure(command, out.data);
  const uint32_t txEpoch = canTxEpochSnapshot();
  esp_err_t err = ESP_FAIL;
  const bool attempted = canTxNativeASend(&out, txEpoch, err, nullptr);
  return attempted && err == ESP_OK;
}

static bool tsl9InputSendCanB(const twai_message_t &stock,
                              const Tsl9InputCommandPure &command) {
  twai_message_t out = stock;
  tsl9InputApplyCommandPure(command, out.data);
  const uint32_t txEpoch = canTxEpochSnapshot();
  const esp_err_t err = canTxTwaiTransmitWithMask(&out, txEpoch, CAN_TX_FRESH_VH);
  researchCaptureObserveTxVh((uint16_t)out.identifier, out.data_length_code,
                             out.data, err == ESP_OK);
  return err == ESP_OK;
}

template <typename Frame>
static void tsl9InputServiceRoute(bool onBodyCanA, const Frame &cached,
    const volatile bool &templateValid, const volatile uint32_t &templateMs,
    bool (*send)(const Frame &, const Tsl9InputCommandPure &)) {
  const uint32_t now = (uint32_t)millis();
  Tsl9InputInputsPure in = tsl9InputInputsSnapshot(now, onBodyCanA);
  Tsl9InputCommandPure command = {};
  Frame stock = {};
  bool haveTemplate = false;
  portENTER_CRITICAL(&tsl9InputMux);
  haveTemplate = templateValid;
  in.templateFresh = haveTemplate &&
      (uint32_t)(now - templateMs) <=
          tsl9InputTemplateMaxAgeMsPure(in.mode);
  command = tsl9InputScheduler.service(in);
  if (haveTemplate) stock = cached;
  portEXIT_CRITICAL(&tsl9InputMux);
  if (command.kind == TSL9_INPUT_COMMAND_NONE_PURE) return;
  const bool ok = haveTemplate && in.templateFresh &&
      send(stock, command);
  Tsl9InputCommandPure cleanup = {};
  const uint32_t randomValue = command.kind == TSL9_INPUT_COMMAND_STEP_PURE
      ? esp_random() : 0u;
  portENTER_CRITICAL(&tsl9InputMux);
  if (ok) tsl9InputTxOk++; else tsl9InputTxFail++;
  if (command.kind == TSL9_INPUT_COMMAND_CENTER_PURE) tsl9InputCleanupTx++;
  cleanup = tsl9InputScheduler.onCommandResult(
      command, ok, (uint32_t)millis(), randomValue);
  portEXIT_CRITICAL(&tsl9InputMux);
  if (cleanup.kind != TSL9_INPUT_COMMAND_NONE_PURE) {
    const bool cleanupOk = haveTemplate && in.templateFresh &&
        send(stock, cleanup);
    portENTER_CRITICAL(&tsl9InputMux);
    if (cleanupOk) tsl9InputTxOk++; else tsl9InputTxFail++;
    tsl9InputCleanupTx++;
    (void)tsl9InputScheduler.onCommandResult(
        cleanup, cleanupOk, (uint32_t)millis(), 0u);
    portEXIT_CRITICAL(&tsl9InputMux);
  }
}

static void tsl9InputServiceCanA() {
  tsl9InputServiceRoute(true, tsl9InputCanATemplate, tsl9InputCanATemplateValid,
      tsl9InputCanATemplateMs, tsl9InputSendCanA);
}

static void tsl9InputServiceCanB() {
  // 2024 Model Y always uses Body CAN A for TSL9 scroll input.
}

static bool tsl9InputQuiesceForConfig() {
  // Web/config code only requests quiesce. The route-owning CAN task remains
  // the sole scheduler/TX executor, so an already-issued command keeps the
  // scheduler active/cleanup-pending until that same task reports its result.
  portENTER_CRITICAL(&tsl9InputMux);
  (void)tsl9InputScheduler.requestConfigQuiesce(
      TSL9_INPUT_FAILURE_MODE_CHANGED_PURE, (uint32_t)millis());
  const bool complete = tsl9InputScheduler.configQuiesceComplete();
  portEXIT_CRITICAL(&tsl9InputMux);
  return complete;
}

static void blinkATxTick() {
  static uint32_t lastTxMs = 0;
  const uint32_t now = (uint32_t)millis();
  uint8_t turn = STALK_IDLE;
  portENTER_CRITICAL(&blinkAMux);
  if (oneShotTurn != STALK_IDLE && (int32_t)(oneShotUntil - now) > 0) {
    turn = oneShotTurn;
  } else {
    oneShotTurn = STALK_IDLE;
    oneShotDirect = false;
    oneShotSource = BLINKER_TX_SOURCE_NONE_PURE;
    oneShotUntil = 0;
    oneShotReleaseAt = 0;
  }
  activeTurn = turn;
  portEXIT_CRITICAL(&blinkAMux);
  if (turn == STALK_IDLE) return;
  if ((uint32_t)(now - lastTxMs) < BLINKA_TX_PERIOD_MS) return;
  lastTxMs = now;
  sendStalkFrameCanA(turn, canTxEpochSnapshot(), true);
}

static void nagApGateSnapshot(bool &validOut, bool &activeOut) {
    portENTER_CRITICAL(&stateMux);
    validOut = dasAutopilotStateValid;
    activeOut = gateAPActive;
    portEXIT_CRITICAL(&stateMux);
}

// NAG transport gate: inject only while the active topology has a valid
// latched DAS state saying AP is active. YL sources that state from Party CAN;
// Standard Party+Chassis sources it from Chassis CAN B. No AP age timeout is used.
static bool nagApInjectionGateOpen() {
    bool ap, valid;
    portENTER_CRITICAL(&stateMux);
    ap = gateAPActive;
    valid = dasAutopilotStateValid;
    portEXIT_CRITICAL(&stateMux);
    return valid && ap;
}


static void handle280(const uint8_t *data) {
    if (!data) return;
    sumRx280++;
    const uint32_t now = (uint32_t)millis();
    const uint8_t gear = readVehicleGear(data);
    const int gs = gearState(gear);
    const bool aca = (data[6] & 0x04) != 0;
    int prevGs;
    const bool countryBarrierLocked = txBarrierLock();
    portENTER_CRITICAL(&stateMux);
    prevGs = gear118State;
    if (gs >= 0) {
        gear118State = (int8_t)gs;
        gear118Raw = gear;
        gear118Ms = now;
    }

    SummonV26CompatStatePure compat = {
        gateParked, gateSummoning, lastAca, sprSeen, last280Millis};
    summonV26CompatApply118Pure(compat, (int8_t)gs, aca, now);
    gateParked = compat.parked;
    gateSummoning = compat.summoning;
    lastAca = compat.acaActive;
    sprSeen = compat.sprSeen;
    last280Millis = compat.last118Ms;

    acaValid = true;
    lastAcaMillis = now;
    refreshSummonDerivedStateLocked(now, countryBarrierLocked);
    portEXIT_CRITICAL(&stateMux);
    txBarrierUnlock(countryBarrierLocked);
    pedalMapClearSessionOnParkTransition(prevGs, gs);
}

static void handle390(const uint8_t *data) {
    if (!data) return;
    sumRx390++;
    const uint32_t now = (uint32_t)millis();
    const uint8_t gear = readVehicleGear(data);
    const int gs = gearState(gear);
    if (gs < 0) {
      return;
    }

    int prevGs;
    const bool countryBarrierLocked = txBarrierLock();
    portENTER_CRITICAL(&stateMux);
    prevGs = gear186State;
    gear186State = (int8_t)gs;
    gear186Raw = gear;
    gear186Ms = now;

    SummonV26CompatStatePure compat = {
        gateParked, gateSummoning, lastAca, sprSeen, last280Millis};
    const SummonRoutePure route = activeSummonRoute();
    summonV26CompatApply186Pure(
        compat, (int8_t)gs, now, PARKED_TIMEOUT_MS,
        route.valid && route.allow186Fallback);
    gateParked = compat.parked;
    gateSummoning = compat.summoning;
    lastAca = compat.acaActive;
    sprSeen = compat.sprSeen;
    last280Millis = compat.last118Ms;

    refreshSummonDerivedStateLocked(now, countryBarrierLocked);
    portEXIT_CRITICAL(&stateMux);
    txBarrierUnlock(countryBarrierLocked);
    pedalMapClearSessionOnParkTransition(prevGs, gs);
}

static void handle921(const uint8_t *data, uint8_t dlc) {
    const DasStatus399Pure das = dasStatus399DecodePure(data, dlc);
    if (!das.valid) return;
    sumRx921++;
    const uint32_t now = (uint32_t)millis();
    const uint8_t dasState4 = das.apState;
    const uint8_t handsOnState = das.handsOnState;
    const bool alcValid = (dlc >= 7);
    const uint8_t alcState = alcValid ? readDASAutoLaneChangeState(data) : 0xFF;
    const bool ap = dasStateApActivePure(true, dasState4);
    const bool noa = dasStateNoaPure(true, dasState4);
    bool wasAp, wasNoa, wasScrollAp;
    const bool scrollAp = dasStateApActivePure(true, dasState4);
    const bool countryBarrierLocked = txBarrierLock();
    portENTER_CRITICAL(&stateMux);
    wasAp = gateAPActive;
    wasNoa = gateNOAActive;
    wasScrollAp = dasStateApActivePure(dasAutopilotStateValid, dasAutopilotState4);
    r79ApGateObserveLocked(now);
    if (wasAp && !ap) r79PostApOffHold = true;
    if (ap && !wasAp) {
      driverMonitoringApEnteredMs = now ? now : 1u;
    } else if (!ap) {
      driverMonitoringApEnteredMs = 0u;
    }
    gateAPActive = ap;
    gateNOAActive = noa;
    dasAutopilotState4 = dasState4;
    dasAutopilotStateValid = true;
    apDisplayObserveValidPure(apDisplayHold, dasState4);
    dasAutoLaneChangeState = alcState;
    dasAutoLaneChangeStateValid = alcValid;
    lastDASStatusMillis = now;
    refreshSummonDerivedStateLocked(now, countryBarrierLocked);
    portEXIT_CRITICAL(&stateMux);
    // Cancel delayed/retry work and revoke the native pending priority slot
    // under the enqueue barrier, even when AP Control itself is bypassed.
    // The driver rejects old generations before loading hardware; a frame
    // already transmitting on the physical bus cannot be recalled.
    if (wasAp && !ap && countryBarrierLocked) mux1CancelPendingLocked();
    txBarrierUnlock(countryBarrierLocked);

    // Chassis and Party 0x399 share the bit42..45 Hands-On decoder. Sharing
    // one epoch prevents 3 -> 4 -> 5 from retriggering.
    nagObserveHandsOnState(handsOnState, now);

    (void)wasNoa;
    if (wasScrollAp && !scrollAp)
      tsl9InputRequestCancel(TSL9_INPUT_FAILURE_WARNING_CLEARED_PURE, false);

    // Keep NAG continuity diagnostics scoped to the current AP session.
    nagDiagApTransition(ap, wasAp, now);
    // Mode B should begin with a fresh burst when AP transitions OFF -> ON.
    if (ap && !wasAp) nagModeBPhaseStartMs = now;
    // Mode H never resumes an event across an AP boundary. Both engagement
    // and disengagement invalidate the current descriptor and session seed.
    nagHumanRuntimeApTransition(ap, wasAp);
}

static void handle1016(const uint8_t *data, uint8_t dlc) {
    if (!data || dlc < 4) return;
    sumRx1016++;
    const uint32_t now = (uint32_t)millis();
    const uint8_t spr = (data[3] >> 4) & 0x0F;


    const bool countryBarrierLocked = txBarrierLock();
    portENTER_CRITICAL(&stateMux);
    lastSprRaw = spr;
    sprValid = true;
    lastSprMillis = now;

    SummonV26CompatStatePure compat = {
        gateParked, gateSummoning, lastAca, sprSeen, last280Millis};
    summonV26CompatApplySprPure(compat, spr);
    gateParked = compat.parked;
    gateSummoning = compat.summoning;
    lastAca = compat.acaActive;
    sprSeen = compat.sprSeen;
    last280Millis = compat.last118Ms;

    refreshSummonDerivedStateLocked(now, countryBarrierLocked);
    portEXIT_CRITICAL(&stateMux);
    txBarrierUnlock(countryBarrierLocked);
}

static bool visionControlSupported() {
  return vehicleProfileTopologyValid(activeVehicleProfile, activeVehicleTopology);
}

static bool visionControlBusSupported(uint8_t bus) {
  return visionControlBusSupportedPure(activeVehicleProfile, activeVehicleTopology, bus);
}

static uint8_t visionControlBusSnapshot() {
  portENTER_CRITICAL(&r79LabMux);
  const uint8_t bus = visionControlBus;
  portEXIT_CRITICAL(&r79LabMux);
  return bus;
}

static bool visionControlRequestDisabled() {
  portENTER_CRITICAL(&r79LabMux);
  const bool disabled = visionControlRequestDisabledState;
  portEXIT_CRITICAL(&r79LabMux);
  return disabled;
}

static void visionControlCacheStock(uint8_t bus, const uint8_t *raw,
                                    uint32_t epoch, uint32_t receivedMs) {
  if (!visionControlBusSupported(bus)) return;
  portENTER_CRITICAL(&r79LabMux);
  VisionControlStockPure &stock = visionControlStock[bus];
  stock.valid = true; memcpy(stock.raw, raw, 8u);
  stock.lastMs = receivedMs; stock.epoch = epoch;
  stock.profile = activeVehicleProfile; stock.topology = activeVehicleTopology; ++stock.rx;
  portEXIT_CRITICAL(&r79LabMux);
}

// Caller holds the shared TX barrier. No lookup of a different physical bus.
static bool visionControlGateOpen(uint8_t bus, uint32_t now) {
  if (bus > 1u || !visionControlBusSupported(bus)) return false;
  bool selected; uint8_t configured; VisionControlStockPure stock;
  portENTER_CRITICAL(&r79LabMux);
  selected = visionControlRequestDisabledState; configured = visionControlBus;
  stock = visionControlStock[bus];
  portEXIT_CRITICAL(&r79LabMux);
  bool apValid; uint8_t apState; uint32_t apMs;
  portENTER_CRITICAL(&stateMux);
  apValid = dasAutopilotStateValid; apState = dasAutopilotState4; apMs = lastDASStatusMillis;
  portEXIT_CRITICAL(&stateMux);
  const uint8_t mask = bus == 0u ? CAN_TX_FRESH_VH : CAN_TX_FRESH_PARTY;
  const bool transport = !canTxAdministrativeHold && (bus == 0u ? twaiReady : nativeAReady) &&
      canTxBarrierAllowsMaskedPure(canTxBarrierState, stock.epoch, mask);
  const bool stockValid = stock.valid && stock.profile == activeVehicleProfile &&
      stock.topology == activeVehicleTopology;
  return configured == bus && visionControlGatePure(selected, true, true,
      transport, apValid, apState, now, apMs, stockValid, stock.lastMs);
}

static bool visionControlApplyFinal(uint8_t *data, uint8_t bus) {
  const uint32_t now = (uint32_t)millis();
  return visionControlApplyPure(data, 8u, visionControlGateOpen(bus, now));
}

static void visionControlRecordTx(bool changed, uint8_t bus, bool ok) {
  if (!changed) return;
  portENTER_CRITICAL(&r79LabMux);
  if (bus == visionControlBus) {
    if (ok) ++visionControlTxOk; else ++visionControlTxFail;
  }
  portEXIT_CRITICAL(&r79LabMux);
}

static void visionControlCfgLoad() {
  Preferences p; uint16_t selection = 0u;
  if (p.begin("labv3fd", true)) { selection = p.getUShort("selection", 0u); p.end(); }
  if ((selection & (uint16_t)~0x0101u) != 0u) selection = 0u;
  uint8_t bus = (uint8_t)(selection >> 8);
  portENTER_CRITICAL(&r79LabMux);
  visionControlRequestDisabledState = (selection & 1u) != 0u;
  visionControlBus = bus;
  portEXIT_CRITICAL(&r79LabMux);
}

static bool visionControlApplySettings(bool disabled, uint8_t bus) {
  if (bus > 1u || !visionControlSupported()) return false;
  if (!visionControlBusSupported(bus) || !canTxBarrierMutex) return false;
  Preferences p;
  if (!p.begin("labv3fd", false)) return false;
  const uint16_t selection = (uint16_t)(disabled ? 1u : 0u) | ((uint16_t)bus << 8);
  const bool saved = P4_CAN_DIAG_NVS_WRITE(1, p.putUShort("selection", selection)) == sizeof(uint16_t);
  p.end();
  if (!saved) return false;
  if (xSemaphoreTake(canTxBarrierMutex, portMAX_DELAY) != pdTRUE) return false;
  if (saved) {
    portENTER_CRITICAL(&r79LabMux);
    visionControlRequestDisabledState = disabled; visionControlBus = bus;
    ++visionControlGeneration;
    portEXIT_CRITICAL(&r79LabMux);
    mux1CancelPendingLocked();
  }
  xSemaphoreGive(canTxBarrierMutex);
  return saved;
}

static bool visionControlApplySelection(bool disabled) {
  return visionControlApplySettings(disabled, visionControlBusSnapshot());
}

static bool visionControlApplyBus(uint8_t bus) {
  return visionControlApplySettings(visionControlRequestDisabled(), bus);
}

static String getVisionControlStatsJson() {
  const uint32_t now = (uint32_t)millis();
  uint32_t epoch = 0u; uint8_t freshMask = 0u;
  bool readyB = false, readyA = false, held = true;
  if (canTxBarrierMutex && xSemaphoreTake(canTxBarrierMutex, 0) == pdTRUE) {
    epoch = canTxBarrierState.epoch; freshMask = canTxBarrierState.freshMask;
    readyB = twaiReady; readyA = nativeAReady; held = canTxAdministrativeHold;
    xSemaphoreGive(canTxBarrierMutex);
  }
  VisionControlStockPure stock = {}; bool disabled; uint8_t bus; uint32_t txOk, txFail;
  portENTER_CRITICAL(&r79LabMux);
  disabled = visionControlRequestDisabledState; bus = visionControlBus;
  if (bus <= 1u) stock = visionControlStock[bus];
  txOk = visionControlTxOk; txFail = visionControlTxFail;
  portEXIT_CRITICAL(&r79LabMux);
  bool apValid; uint8_t apState; uint32_t apMs;
  portENTER_CRITICAL(&stateMux);
  apValid = dasAutopilotStateValid; apState = dasAutopilotState4; apMs = lastDASStatusMillis;
  portEXIT_CRITICAL(&stateMux);
  const bool supported = visionControlSupported(), busSupported = visionControlBusSupported(bus);
  const bool valid = stock.valid && stock.epoch == epoch && stock.profile == activeVehicleProfile &&
      stock.topology == activeVehicleTopology;
  const uint32_t age = valid ? (uint32_t)(now - stock.lastMs) : UINT32_MAX;
  const bool fresh = valid && age <= VISION_CONTROL_FRESH_MS_PURE;
  const bool apFresh = apValid && (uint32_t)(now - apMs) <= VISION_CONTROL_FRESH_MS_PURE;
  const bool apActive = apValid && apState >= 3u && apState <= 6u;
  const uint8_t mask = bus == 0u ? CAN_TX_FRESH_VH : CAN_TX_FRESH_PARTY;
  const bool transport = epoch != 0u && !held && (bus == 0u ? readyB : readyA) &&
      (freshMask & mask) == mask;
  const bool gate = visionControlGatePure(disabled, true, busSupported,
      transport, apValid, apState, now, apMs, valid, stock.lastMs);
  const int32_t raw = valid ? (int32_t)((stock.raw[6] >> 1) & 1u) : -1;
  const char *state = !supported || !busSupported ? "UNSUPPORTED" : !disabled ? "OFF" :
      !fresh || !transport ? "WAIT_STOCK" : !apFresh || !apActive ? "WAIT_AP" : raw == 0 ? "STOCK_ZERO" : "READY";
  String json; JsonWriterArduino jw(json);
  jw.boolean("requestDisabled", disabled); jw.u32("bus", bus);
  jw.boolean("supported", supported); jw.boolean("busSupported", busSupported);
  jw.boolean("bodySupported", visionControlBusSupported(1u)); jw.boolean("labEnabled", true);
  jw.boolean("busSelectorVisible", true);
  jw.boolean("apActive", apActive); jw.boolean("apFresh", apFresh);
  jw.boolean("stockValid", valid); jw.i32("stockBit", raw);
  jw.u32("rxAgeMs", age); jw.u32("rxCount", stock.rx); jw.boolean("gateOpen", gate);
  jw.u32("txOk", txOk); jw.u32("txFail", txFail); jw.string("state", state);
  jw.finish(); return json;
}

// Retired options cannot affect runtime, even if cleanup cannot open NVS.
// Remove only their two keys; preserve other lab3f8 data and all namespaces.
static void retiredLabSpeedSettingsCleanup() {
    Preferences p;
    if (!p.begin("lab3f8", false)) return;
    if (p.isKey("visionDisabled")) (void)P4_CAN_DIAG_NVS_WRITE(1, p.remove("visionDisabled"));
    if (p.isKey("adaptiveOff")) (void)P4_CAN_DIAG_NVS_WRITE(1, p.remove("adaptiveOff"));
    p.end();
}

// Called with canTxBarrierMutex held. Rebuild from the received stock frame,
// Preserve source freshness, cancellation and the surviving field gates.
static bool r79FastReactiveGateOpen(uint8_t *diagnosticReason = nullptr);

// Reference live AP permission expiry without extending the separate quiet
// deadline. Fresh allowed observations renew permission; revocation changes generation.
static void r79PriorityLimitDeadline(p4_twai_priority_guard_t &priority) {
  portENTER_CRITICAL(&stateMux);
  r79NativeApPermissionPublishLocked((uint32_t)millis());
  if (r79ApGateConfig.enabled)
    priority.permission_deadline_ms = &r79NativeApDeadlineMs;
  portEXIT_CRITICAL(&stateMux);
}

static esp_err_t r79ApGateTransmitOnce(
    const twai_message_t *msg, uint16_t /*waitMs*/, uint32_t expectedGeneration) {
  if (!msg) return ESP_ERR_INVALID_ARG;
  uint8_t diagnosticReason = p4_r79_timing::NONE;
  if (!canTxBarrierMutex || xSemaphoreTake(canTxBarrierMutex, 0) != pdTRUE) {
    // A missing transport lock is invalid; contention is temporary admission
    // backpressure and must retain the same bounded recovery as a busy slot.
    const esp_err_t error = canTxBarrierMutex ? ESP_ERR_TIMEOUT : ESP_ERR_INVALID_STATE;
    p4R79TimingGateRejected(p4CanBusB(), msg, 0u, error, p4_r79_timing::BARRIER_BUSY, p4CanReadinessMask());
    return error;
  }
  esp_err_t err = ESP_ERR_INVALID_STATE;
  bool timingDriverCalled = false;
  if (p4_r79_timing::check(r79ApGateGenerationSnapshot() == expectedGeneration, p4_r79_timing::GENERATION_CHANGED, diagnosticReason) &&
      r79FastReactiveGateOpen(&diagnosticReason) && p4_r79_timing::check(r79ApGateGenerationSnapshot() == expectedGeneration, p4_r79_timing::GENERATION_CHANGED, diagnosticReason))
    {
      twai_message_t finalOut = *msg;
      r79DmsApplyFinal(finalOut.data);

      const bool visionChanged = visionControlApplyFinal(finalOut.data, VISION_CONTROL_CHASSIS_PURE);
      if (r79FastReactiveGateOpen(&diagnosticReason) && p4_r79_timing::check(r79ApGateGenerationSnapshot() == expectedGeneration, p4_r79_timing::GENERATION_CHANGED, diagnosticReason))
        {
          timingDriverCalled = true;
          p4_twai_priority_guard_t priority = {
              &r79ApGateGeneration, expectedGeneration, nullptr, 0u,
              &canTxAdministrativeHold, false, 0u, P4_TWAI_TX_SOURCE_R79_IMMEDIATE};
          r79PriorityLimitDeadline(priority);
          err = p4CanSendR79B(&finalOut, priority);
        }
      visionControlRecordTx(visionChanged, VISION_CONTROL_CHASSIS_PURE, err == ESP_OK);

      canBTraceRecordTx(&finalOut, err);
    }
  xSemaphoreGive(canTxBarrierMutex);
  if (!timingDriverCalled)
    p4R79TimingGateRejected(p4CanBusB(), msg, 0u, err, diagnosticReason, p4CanReadinessMask());
  return err;
}

// Keep the selected admission budget, but never wait while owning the shared
// TX barrier. Each attempt recomposes and rechecks authorization.
static esp_err_t r79ApGateTransmitGuarded(const twai_message_t *msg, uint16_t waitMs, uint32_t expectedGeneration) {
  const uint32_t startedMs = (uint32_t)millis();
  esp_err_t err = ESP_ERR_TIMEOUT;
  bool attempted = false;
  for (;;) {
    // A final zero-wait attempt at the budget boundary is permitted, but an
    // overslept tick must not extend it. Retain one authorized fallback for
    // the original input, then yield to any newly queued MUX1.
    if (attempted && ((uint32_t)((uint32_t)millis() - startedMs) > waitMs ||
                      !p4CanR79InputCurrent())) return err;
    err = r79ApGateTransmitOnce(msg, 0u, expectedGeneration);
    attempted = true;
    if (err != ESP_ERR_TIMEOUT || waitMs == 0u ||
        (uint32_t)((uint32_t)millis() - startedMs) >= waitMs) return err;
    if (!p4CanR79InputCurrent()) return err;
    vTaskDelay(1);
  }
}

static esp_err_t r79LabDirectTwaiTransmit(
    const twai_message_t *msg, uint16_t waitMs, uint32_t apGeneration) {
  if (!msg) return ESP_ERR_INVALID_ARG;
  uint8_t diagnosticReason = p4_r79_timing::NONE;
  if (!p4_r79_timing::check(!canTxAdministrativeHold, p4_r79_timing::ADMIN_HOLD, diagnosticReason) ||
      !p4_r79_timing::check(twaiReady, p4_r79_timing::TRANSPORT_NOT_READY, diagnosticReason)) {
    canBTraceRecordTx(msg, ESP_ERR_INVALID_STATE);
    p4R79TimingGateRejected(p4CanBusB(), msg, pdMS_TO_TICKS(waitMs), ESP_ERR_INVALID_STATE, diagnosticReason, p4CanReadinessMask());
    return ESP_ERR_INVALID_STATE;
  }
  const esp_err_t err = r79ApGateTransmitGuarded(msg, waitMs, apGeneration);
  return err;
}

static esp_err_t r79LabDirectTwaiTransmitOnce(
    const twai_message_t *msg, uint16_t /*waitMs*/,
    const volatile uint32_t *generation, uint32_t expectedGeneration,
    uint32_t apGeneration, const uint32_t *hardDeadline = nullptr,
    bool requireRetryEligibility = false,
    const uint32_t *retryAuthorityGeneration = nullptr) {
  if (!msg || !generation) return ESP_ERR_INVALID_ARG;
  uint8_t diagnosticReason = p4_r79_timing::NONE;
  if (canTxAdministrativeHold) {
    diagnosticReason = p4_r79_timing::ADMIN_HOLD;
    canBTraceRecordTx(msg, ESP_ERR_INVALID_STATE);
    p4R79TimingGateRejected(p4CanBusB(), msg, 0u, ESP_ERR_INVALID_STATE, diagnosticReason, p4CanReadinessMask());
    return ESP_ERR_INVALID_STATE;
  }
  if (!canTxBarrierMutex || xSemaphoreTake(canTxBarrierMutex, 0) != pdTRUE) {
    // A missing transport lock is invalid; contention is temporary admission
    // backpressure and must retain the same bounded recovery as a busy slot.
    const esp_err_t error = canTxBarrierMutex ? ESP_ERR_TIMEOUT : ESP_ERR_INVALID_STATE;
    canBTraceRecordTx(msg, error);
    p4R79TimingGateRejected(p4CanBusB(), msg, 0u, error, p4_r79_timing::BARRIER_BUSY, p4CanReadinessMask());
    return error;
  }
  esp_err_t err = ESP_ERR_INVALID_STATE;
  bool timingDriverCalled = false;
  if (p4_r79_timing::check(!requireRetryEligibility || r79RetryEligible((uint32_t)millis()),
          p4_r79_timing::POLICY_GATE, diagnosticReason) &&
      p4_r79_timing::check(!canTxAdministrativeHold, p4_r79_timing::ADMIN_HOLD, diagnosticReason) && p4_r79_timing::check(twaiReady, p4_r79_timing::TRANSPORT_NOT_READY, diagnosticReason) &&
      p4_r79_timing::check(canTxCancellationGenerationSnapshot(generation) == expectedGeneration, p4_r79_timing::CANCELLED, diagnosticReason) &&
      p4_r79_timing::check(r79ApGateGenerationSnapshot() == apGeneration, p4_r79_timing::GENERATION_CHANGED, diagnosticReason) &&
      r79FastReactiveGateOpen(&diagnosticReason) && p4_r79_timing::check(r79ApGateGenerationSnapshot() == apGeneration, p4_r79_timing::GENERATION_CHANGED, diagnosticReason))
    {
      twai_message_t finalOut = *msg;
      r79DmsApplyFinal(finalOut.data);

      const bool visionChanged = visionControlApplyFinal(finalOut.data, VISION_CONTROL_CHASSIS_PURE);
      if (p4_r79_timing::check(!requireRetryEligibility || r79RetryEligible((uint32_t)millis()),
              p4_r79_timing::POLICY_GATE, diagnosticReason) &&
          r79FastReactiveGateOpen(&diagnosticReason) && p4_r79_timing::check(r79ApGateGenerationSnapshot() == apGeneration, p4_r79_timing::GENERATION_CHANGED, diagnosticReason) &&
          p4_r79_timing::check(canTxCancellationGenerationSnapshot(generation) == expectedGeneration, p4_r79_timing::CANCELLED, diagnosticReason) &&
          p4_r79_timing::check(!hardDeadline || !r79FixedDeadlineExpiredPure(
              (uint32_t)millis(), *hardDeadline), p4_r79_timing::POLICY_GATE, diagnosticReason))
        {
          p4_twai_priority_guard_t priority = {
              &r79ApGateGeneration, apGeneration, generation, expectedGeneration,
              &canTxAdministrativeHold, hardDeadline != nullptr,
              hardDeadline ? *hardDeadline : 0u,
              (uint8_t)(generation == &r79Mode1PostMux2Generation
                  ? P4_TWAI_TX_SOURCE_R79_PERIODIC : P4_TWAI_TX_SOURCE_R79_IMMEDIATE)};
          r79PriorityLimitDeadline(priority);
          if (p4_r79_timing::check(!requireRetryEligibility ||
                  r79RetryGuardCapture(priority, (uint32_t)millis(), retryAuthorityGeneration),
                  p4_r79_timing::POLICY_GATE, diagnosticReason)) {
            timingDriverCalled = true;
            err = p4CanSendR79B(&finalOut, priority);
          }
        }
      visionControlRecordTx(visionChanged, VISION_CONTROL_CHASSIS_PURE, err == ESP_OK);

      canBTraceRecordTx(&finalOut, err);
    }
  xSemaphoreGive(canTxBarrierMutex);
  if (!timingDriverCalled)
    p4R79TimingGateRejected(p4CanBusB(), msg, 0u, err, diagnosticReason, p4CanReadinessMask());
  return err;
}

// Keep the selected admission budget, but never wait while owning the shared
// TX barrier. Each attempt recomposes and rechecks authorization.
static esp_err_t r79LabDirectTwaiTransmitGuarded(const twai_message_t *msg, uint16_t waitMs,
    const volatile uint32_t *generation, uint32_t expectedGeneration,
    uint32_t apGeneration, const uint32_t *hardDeadline = nullptr,
    bool requireRetryEligibility = false,
    const uint32_t *retryAuthorityGeneration = nullptr) {
  const uint32_t startedMs = (uint32_t)millis();
  esp_err_t err = ESP_ERR_TIMEOUT;
  bool attempted = false;
  const bool immediateRetry = requireRetryEligibility &&
      generation == &r79ApGateGeneration;
  for (;;) {
    if (attempted && (uint32_t)((uint32_t)millis() - startedMs) > waitMs)
      return err;
    // Let the single RX owner compose a newer queued MUX1 instead of spending
    // the old recovery budget ahead of it, including arrivals during a wait.
    if (immediateRetry && !p4CanR79InputCurrent()) return ESP_ERR_TIMEOUT;
    err = r79LabDirectTwaiTransmitOnce(msg, 0u, generation, expectedGeneration, apGeneration, hardDeadline, requireRetryEligibility, retryAuthorityGeneration);
    attempted = true;
    if (err != ESP_ERR_TIMEOUT || waitMs == 0u ||
        (uint32_t)((uint32_t)millis() - startedMs) >= waitMs) return err;
    if (immediateRetry && !p4CanR79InputCurrent()) return ESP_ERR_TIMEOUT;
    vTaskDelay(1);
  }
}

static bool r79Mode1PostMux2GenerationCurrent(uint32_t expectedGeneration) {
  return canTxCancellationGenerationSnapshot(
      &r79Mode1PostMux2Generation) == expectedGeneration;
}

static void r79RetryCancel(bool periodicOnly = false) {
  portENTER_CRITICAL(&r79LabMux);
  // Periodic admission owns a shorter MUX-bounded native request. Acceptance
  // must not consume an independent immediate recovery that can outlive it.
  if (periodicOnly && r79RetryPending &&
      r79RetryOriginKind == R79LAB_TX_IMMEDIATE) {
    portEXIT_CRITICAL(&r79LabMux);
    return;
  }
  r79RetryPending = false;
  r79RetryIndex = 0;
  r79RetryOriginKind = R79LAB_TX_NONE;
  r79RetryDueMs = 0;
  r79RetryGeneration = 0u;
  r79RetryApOnly = false;
  r79RetryApGeneration = 0u;
  portEXIT_CRITICAL(&r79LabMux);
}

static void r79RetrySchedule(
    uint8_t originKind, uint32_t now, uint32_t expectedGeneration = 0u) {
  const uint16_t delayMs = r79RetryDelayMsPure(0);
  if (!delayMs || !r79FastReactiveGateOpen() ||
      !r79RetryEligible((uint32_t)millis())) return;
  p4_twai_priority_guard_t authority = {};
  if (!r79RetryGuardCapture(authority, (uint32_t)millis())) return;
  // A reservation is not TX authorization. Never require the contended TX
  // barrier here; actual admission rechecks permission/generation/deadline.
  // No stateMux acquisition while owning r79LabMux.
  portENTER_CRITICAL(&r79LabMux);
  const bool current = originKind == R79LAB_TX_IMMEDIATE
      ? r79ApGateGenerationSnapshot() == expectedGeneration
      : r79Mode1PostMux2GenerationCurrent(expectedGeneration);
  if (!current) { portEXIT_CRITICAL(&r79LabMux); return; }
  const bool existingCurrent = r79RetryPending &&
      (!r79RetryApOnly || r79RetryApGeneration == __atomic_load_n(
          &r79NativeRetryGeneration, __ATOMIC_ACQUIRE)) &&
      (r79RetryOriginKind == R79LAB_TX_IMMEDIATE
          ? r79ApGateGenerationSnapshot() == r79RetryGeneration
          : r79Mode1PostMux2GenerationCurrent(r79RetryGeneration));
  if (existingCurrent &&
      (r79RetryOriginKind == originKind || r79RetryOriginKind == R79LAB_TX_IMMEDIATE)) {
    // New failures cannot restart an existing budget or postpone its due time.
    // Periodic work must never replace immediate recovery.
    portEXIT_CRITICAL(&r79LabMux);
    return;
  }
  const uint32_t nextDue = now + delayMs;
  if (!existingCurrent) {
    r79RetryIndex = 0;
    r79RetryDueMs = nextDue;
  } else if ((int32_t)(nextDue - r79RetryDueMs) < 0) {
    // Promote periodic recovery to immediate without losing its earlier slot.
    r79RetryDueMs = nextDue;
  }
  r79RetryPending = true;
  r79RetryOriginKind = originKind;
  r79RetryGeneration = expectedGeneration;
  r79RetryApOnly = authority.retry_generation != nullptr;
  r79RetryApGeneration = authority.expected_retry_generation;
  r79RetryScheduled++;
  portEXIT_CRITICAL(&r79LabMux);
}

// Minimal authorization gate for the d2 receive-synchronized fast path. This
// deliberately preserves the existing v3.6 fail-open policy: unknown/stale
// gear or DAS does not suppress R79. Only the already-established manual D/R
// latch blocks TX, while AP or confirmed Summon wins exactly as before.
static bool r79FastReactiveGateOpen(uint8_t *diagnosticReason) {
  uint8_t reason = p4_r79_timing::NONE;
  if (canTxAdministrativeHold) {
    if (diagnosticReason) *diagnosticReason = p4_r79_timing::ADMIN_HOLD;
    return false;
  }
  if (!twaiReady) {
    if (diagnosticReason) *diagnosticReason = p4_r79_timing::TRANSPORT_NOT_READY;
    return false;
  }
  bool apActive = false;
  bool summonConfirmed = false;
  bool allowManualDriving = false;
  bool postApOffHold = false;
  R79ManualSuppressionPure manual = {};
  portENTER_CRITICAL(&stateMux);
  apActive = dasStateApActivePure(dasAutopilotStateValid, dasAutopilotState4);
  // 仅使用真实召唤标志 gateSummoning，不再将普通 P 挡驻车误判为召唤；
  // 真实召唤期间 DAS 会报告 apActive，配合 r79TxDecisionPure 可保证全程连续发送。
  summonConfirmed = gateSummoning;
  manual = r79ManualSuppression;
  allowManualDriving = r79ApGateConfig.allowManualDriving;
  postApOffHold = r79PostApOffHold;
  const R79ApGateDecisionPure apDecision = r79ApGateDecisionLocked((uint32_t)millis());
  portEXIT_CRITICAL(&stateMux);
  const R79TxDecisionPure decision = r79TxDecisionPure(apActive, summonConfirmed, manual, allowManualDriving);
  if (postApOffHold)
    reason = p4_r79_timing::POLICY_GATE;
  else if (!decision.txEnabled)
    reason = manual.gearRaw == TESLA_GEAR_R ? p4_r79_timing::MANUAL_R : p4_r79_timing::MANUAL_D;
  else if (!apDecision.allowed)
    reason = apDecision.reason == R79_AP_GATE_BLOCKED_PURE ? p4_r79_timing::AP_BLOCKED :
        apDecision.reason == R79_AP_GATE_WAITING_PURE ? p4_r79_timing::AP_WAITING : p4_r79_timing::AP_UNKNOWN;
  if (diagnosticReason) *diagnosticReason = reason;
  return !postApOffHold && decision.txEnabled && apDecision.allowed;
}

static void r79FastReactiveRecordTxState(esp_err_t err, uint32_t now) {
  if (err != ESP_OK) return;
  portENTER_CRITICAL(&r79LabMux);
  r79LabLastTxMs = now;
  portEXIT_CRITICAL(&r79LabMux);
}

// Receive-synchronized R79 echo. Called as the first special-case operation
// after TWAI dequeues a standard 0x3FD mux1 frame. The production path has one
// fixed bounded 2 ms admission budget with an explicit native R79 priority slot;
// payload authorization and bounded retries remain, without shared FIFO flushes.
static bool r79CopyLatestStock(uint8_t out[8]) {
  bool valid;
  portENTER_CRITICAL(&r79LabMux);
  valid = r79LabStockValid;
  if (valid) memcpy(out, r79LabLastStockRaw, 8);
  portEXIT_CRITICAL(&r79LabMux);
  return valid;
}

static bool r79LabTransmitOnce(const uint8_t *stock, uint32_t now,
                               uint8_t txKind, esp_err_t *errOut,
                               uint16_t waitMs,
                               const volatile uint32_t *generation,
                               uint32_t expectedGeneration, const uint32_t *hardDeadline,
                               const uint32_t *retryAuthorityGeneration) {
  const uint32_t apGeneration = r79ApGateGenerationSnapshot();
  if (errOut) *errOut = ESP_ERR_INVALID_ARG;
  if (!stock) return false;

  const R79RuntimeStatus status = r79RuntimeStatusSnapshot(now);
  if (status.state != R79_TX_STATE_ACTIVE) {
    if (errOut) *errOut = ESP_ERR_INVALID_STATE;
    return false;
  }

  twai_message_t out = {};
  out.identifier = 0x3FD;
  out.data_length_code = 8;
  out.flags = 0;
  memcpy(out.data, stock, 8);
  if (readMuxID(out.data) != 1) return false;
  uint8_t bit18Policy;
  portENTER_CRITICAL(&r79LabMux);
  bit18Policy = r79Bit18Policy;
  portEXIT_CRITICAL(&r79LabMux);
  r79FixedApplyBitsPure(out.data, bit18Policy, false);

  const esp_err_t err = generation
      ? r79LabDirectTwaiTransmitGuarded(
          &out, waitMs, generation, expectedGeneration, apGeneration, hardDeadline,
          txKind == R79LAB_TX_RETRY, retryAuthorityGeneration)
      : r79LabDirectTwaiTransmit(&out, waitMs, apGeneration);
  if (errOut) *errOut = err;
  r79LabRecordTxResult(err == ESP_OK, out, txKind);

  portENTER_CRITICAL(&r79LabMux);
  if (err == ESP_OK) r79LabLastTxMs = now;
  portEXIT_CRITICAL(&r79LabMux);
  return err == ESP_OK;
}

// Production request path preserves the shared TX queue. Congestion uses
// the bounded +5/+15/+30 ms recovery in fresh PARK, READY/ACTIVE or authorized AP.
static bool r79LabTransmitShadow(const uint8_t *stock, uint8_t txKind,
                                 uint32_t hardDeadlineMs,
                                 uint32_t expectedGeneration) {
  const uint32_t now = (uint32_t)millis();
  if (!r79Mode1PostMux2GenerationCurrent(expectedGeneration)) return false;
  if (r79FixedDeadlineExpiredPure(now, hardDeadlineMs)) return false;
  const uint16_t waitMs = r79FixedDeadlineWaitBudgetPure(
      now, hardDeadlineMs, R79_FIXED_FAST_WAIT_MS_PURE);
  esp_err_t err = ESP_ERR_INVALID_ARG;
  if (r79LabTransmitOnce(
          stock, now, txKind, &err, waitMs,
          &r79Mode1PostMux2Generation, expectedGeneration, &hardDeadlineMs, nullptr)) {
    r79RetryCancel(true);
    return true;
  }

  if (!r79RetryEligible(now)) return false;

  const uint32_t retryNow = (uint32_t)millis();
  if (r79RetryEligible(retryNow) &&
      r79Mode1PostMux2GenerationCurrent(expectedGeneration) &&
      r79RuntimeStatusSnapshot(retryNow).state == R79_TX_STATE_ACTIVE &&
      r79FixedDeadlineWaitBudgetPure(
          retryNow, hardDeadlineMs, r79RetryDelayMsPure(0)) ==
          r79RetryDelayMsPure(0)) {
    r79RetrySchedule(txKind, retryNow, expectedGeneration);
  }
  return false;
}

static void r79LabRetryTick() {
  const uint32_t now = (uint32_t)millis();
  bool pending, apOnly;
  uint32_t apAuthority;
  uint8_t retryIndex, originKind;
  uint32_t dueMs, retryGeneration, hardDeadlineMs = 0u;
  portENTER_CRITICAL(&r79LabMux);
  pending = r79RetryPending;
  retryIndex = r79RetryIndex;
  originKind = r79RetryOriginKind;
  dueMs = r79RetryDueMs;
  retryGeneration = r79RetryGeneration;
  apOnly = r79RetryApOnly;
  apAuthority = r79RetryApGeneration;
  portEXIT_CRITICAL(&r79LabMux);
  if (!pending || (int32_t)(now - dueMs) < 0) return;
  if (apOnly && apAuthority != __atomic_load_n(
          &r79NativeRetryGeneration, __ATOMIC_ACQUIRE)) {
    r79RetryCancel(); return;
  }
  if (originKind == R79LAB_TX_IMMEDIATE && r79ApGateGenerationSnapshot() != retryGeneration) {
    r79RetryCancel(); return;
  }

  const R79RuntimeStatus runtime = r79RuntimeStatusSnapshot(now);
  if (!r79RetryEligible(now) ||
      runtime.state != R79_TX_STATE_ACTIVE) {
    r79RetryCancel();
    return;
  }

  // A deferred recovery remains due with the same retry index. Unrelated
  // queued traffic does not defer it; only a newer successfully queued MUX1.
  if (originKind == R79LAB_TX_IMMEDIATE && !p4CanR79InputCurrent()) return;

  if (originKind == R79LAB_TX_PERIODIC) {
    if (!r79Mode1PostMux2GenerationCurrent(retryGeneration)) {
      r79RetryCancel();
      return;
    }
    bool safe = false;
    portENTER_CRITICAL(&r79LabMux);
    safe = r79FixedQuietRetrySafePure(r79FixedQuietState, now);
    hardDeadlineMs = r79FixedQuietHardDeadlinePure(r79FixedQuietState);
    if (!safe) r79QuietGuardSkip++;
    if (!safe) {
      r79RetryPending = false;
      r79RetryIndex = 0;
      r79RetryOriginKind = R79LAB_TX_NONE;
      r79RetryDueMs = 0;
      r79RetryGeneration = 0u;
      r79RetryApOnly = false;
      r79RetryApGeneration = 0u;
    }
    portEXIT_CRITICAL(&r79LabMux);
    if (!safe) return;
  }

  uint8_t stock[8] = {};
  if (!r79CopyLatestStock(stock)) {
    r79RetryCancel();
    return;
  }

  esp_err_t err = ESP_ERR_INVALID_ARG;
  const uint32_t attemptNow = (uint32_t)millis();
  uint16_t waitMs = R79_FIXED_FAST_WAIT_MS_PURE;
  if (originKind == R79LAB_TX_PERIODIC) {
    if (r79FixedDeadlineExpiredPure(attemptNow, hardDeadlineMs)) {
      portENTER_CRITICAL(&r79LabMux);
      r79QuietGuardSkip++;
      r79RetryPending = false;
      r79RetryIndex = 0;
      r79RetryOriginKind = R79LAB_TX_NONE;
      r79RetryDueMs = 0;
      r79RetryGeneration = 0u;
      r79RetryApOnly = false;
      r79RetryApGeneration = 0u;
      portEXIT_CRITICAL(&r79LabMux);
      return;
    }
    waitMs = r79FixedDeadlineWaitBudgetPure(
        attemptNow, hardDeadlineMs, R79_FIXED_FAST_WAIT_MS_PURE);
  }
  portENTER_CRITICAL(&r79LabMux);
  r79LastRetryMs = attemptNow;
  portEXIT_CRITICAL(&r79LabMux);
  const bool ok = r79LabTransmitOnce(
      stock, attemptNow, R79LAB_TX_RETRY, &err, waitMs,
      originKind == R79LAB_TX_PERIODIC ? &r79Mode1PostMux2Generation : &r79ApGateGeneration,
      retryGeneration,
      originKind == R79LAB_TX_PERIODIC ? &hardDeadlineMs : nullptr,
      apOnly ? &apAuthority : nullptr);

  if (ok) {
    portENTER_CRITICAL(&r79LabMux);
    r79RetryTxOk++;
    portEXIT_CRITICAL(&r79LabMux);
    r79RetryCancel();
    return;
  }

  // A newer input may have arrived while admission was contended. Preserve
  // the reservation rather than charging that yield as a failed recovery.
  if (originKind == R79LAB_TX_IMMEDIATE && err == ESP_ERR_TIMEOUT &&
      !p4CanR79InputCurrent()) return;

  const uint8_t nextIndex = (uint8_t)(retryIndex + 1U);
  const uint16_t nextDelayMs = r79RetryDelayMsPure(nextIndex);
  const uint32_t retryNow = (uint32_t)millis();
  const bool deadlineAllowsRetry = originKind != R79LAB_TX_PERIODIC ||
      r79FixedDeadlineWaitBudgetPure(
          retryNow, hardDeadlineMs, nextDelayMs) == nextDelayMs;
  const bool gateOpen = r79FastReactiveGateOpen();
  portENTER_CRITICAL(&r79LabMux);
  // The single CAN-B owner services reservations; settings/cycle cancellation
  // may clear them concurrently. Never resurrect cancelled or replaced work.
  if (!r79RetryPending || r79RetryOriginKind != originKind ||
      r79RetryGeneration != retryGeneration || r79RetryIndex != retryIndex ||
      r79RetryDueMs != dueMs || r79RetryApOnly != apOnly ||
      r79RetryApGeneration != apAuthority) {
    portEXIT_CRITICAL(&r79LabMux); return;
  }
  const bool generationCurrent = gateOpen &&
      (!apOnly || apAuthority == __atomic_load_n(
          &r79NativeRetryGeneration, __ATOMIC_ACQUIRE)) &&
      (originKind == R79LAB_TX_PERIODIC
          ? r79Mode1PostMux2GenerationCurrent(retryGeneration)
          : r79ApGateGenerationSnapshot() == retryGeneration);
  r79RetryTxFail++;
  if (nextIndex >= 3U || !deadlineAllowsRetry || !generationCurrent || err == ESP_ERR_INVALID_STATE) {
    if (generationCurrent && err != ESP_ERR_INVALID_STATE) r79RetryExhausted++;
    r79RetryPending = false;
    r79RetryIndex = 0;
    r79RetryOriginKind = R79LAB_TX_NONE;
    r79RetryDueMs = 0;
    r79RetryGeneration = 0u;
    r79RetryApOnly = false;
    r79RetryApGeneration = 0u;
  } else {
    r79RetryIndex = nextIndex;
    r79RetryDueMs = retryNow + nextDelayMs;
    r79RetryScheduled++;
  }
  portEXIT_CRITICAL(&r79LabMux);
}

// Mode 1 production transport. Accepted stock MUX1 uses the selected historical
// admission budget (Fast Echo or 2 ms with unlocked yields). Recovery
// remains bounded, and accepted stock MUX2 owns one configurable quiet slot.
static bool r79FixedFastEcho(const twai_message_t &src) {
  if (src.data_length_code < 8 || readMuxID(src.data) != 1u) return false;
  const uint32_t apGeneration = r79ApGateGenerationSnapshot();
  const uint32_t now = (uint32_t)millis();
  uint8_t policyReason = p4_r79_timing::NONE;
  if (!r79FastReactiveGateOpen(&policyReason)) {
    p4R79TimingGateRejected(p4CanBusB(), &src, 0u, ESP_ERR_INVALID_STATE, policyReason, p4CanReadinessMask());
    return false;
  }

  uint8_t bit18Policy, waitMode;
  portENTER_CRITICAL(&r79LabMux);
  bit18Policy = r79Bit18Policy;
  waitMode = r79Mode1TxWaitMode;
  portEXIT_CRITICAL(&r79LabMux);
  // Still admit the older authorized fallback, but never spend its selected
  // wait budget preventing an already queued newer MUX1 from being composed.
  const uint16_t waitMs = p4CanR79InputCurrent()
      ? r79Mode1TxWaitMsPure(waitMode) : 0u;

  twai_message_t out = {};
  out.identifier = 0x3FD;
  out.data_length_code = 8;
  out.flags = 0;
  memcpy(out.data, src.data, 8);
  r79FixedApplyBitsPure(out.data, bit18Policy, false);

  const esp_err_t err = r79ApGateTransmitGuarded(&out, waitMs, apGeneration);

  portENTER_CRITICAL(&r79LabMux);
  r79FastEchoAttempts++;
  if (err == ESP_OK) r79FastEchoTxOk++; else r79FastEchoTxFail++;
  portEXIT_CRITICAL(&r79LabMux);
  r79LabRecordTxResult(err == ESP_OK, out, R79LAB_TX_IMMEDIATE);
  r79FastReactiveRecordTxState(err, now);
  if (err == ESP_OK) {
    r79RetryCancel();
    return true;
  }

  const uint32_t retryNow = (uint32_t)millis();
  if (r79RetryEligible(retryNow) &&
      err != ESP_ERR_INVALID_STATE &&
      r79FastReactiveGateOpen()) {
    r79RetrySchedule(R79LAB_TX_IMMEDIATE, retryNow, apGeneration);
  }
  // R79 claimed this stock generation even when queue admission failed; its
  // recovery/retry machinery remains the sole owner of follow-up work.
  return true;
}

static void r79FixedObserveStock(uint8_t mux, uint32_t nowMs) {
  portENTER_CRITICAL(&r79LabMux);
  // Invalidate even after FIRE consumed pending: an older periodic request
  // may still be waiting in the native priority slot. 
  if (mux <= 2u) __atomic_add_fetch(&r79Mode1PostMux2Generation, 1u, __ATOMIC_ACQ_REL);
  const R79FixedQuietObserveResultPure result =
      r79FixedQuietObserveStockPure(
          r79FixedQuietState, mux, nowMs, r79Mode1ReinjectEnabled,
          r79Mode1DelayMs);
  if (result.armed) r79QuietArmCount++;
  if (r79RetryPending && r79RetryOriginKind == R79LAB_TX_PERIODIC) {
    r79RetryPending = false;
    r79RetryIndex = 0;
    r79RetryOriginKind = R79LAB_TX_NONE;
    r79RetryDueMs = 0;
    r79RetryGeneration = 0u;
    r79RetryApOnly = false;
    r79RetryApGeneration = 0u;
  }
  portEXIT_CRITICAL(&r79LabMux);
}

static void r79FixedTick() {
  r79LabRetryTick();
  const uint32_t now = (uint32_t)millis();
  const R79RuntimeStatus runtime = r79RuntimeStatusSnapshot(now);
  uint8_t stock[8] = {};
  bool haveStock = false;
  uint32_t hardDeadlineMs = 0u;
  uint32_t expectedGeneration = 0u;
  R79FixedQuietActionPure action;

  portENTER_CRITICAL(&r79LabMux);
  action = r79FixedQuietStepPure(
      r79FixedQuietState, now, runtime.state == R79_TX_STATE_ACTIVE);
  if (action == R79_FIXED_QUIET_GUARD_SKIP_PURE) {
    r79QuietGuardSkip++;
  } else if (action == R79_FIXED_QUIET_FIRE_PURE) {
    haveStock = r79LabStockValid;
    if (haveStock) memcpy(stock, r79LabLastStockRaw, sizeof(stock));
    hardDeadlineMs = r79FixedQuietHardDeadlinePure(r79FixedQuietState);
    expectedGeneration = canTxCancellationGenerationSnapshot(
        &r79Mode1PostMux2Generation);
    r79QuietFireCount++;
  }
  portEXIT_CRITICAL(&r79LabMux);

  if (action != R79_FIXED_QUIET_FIRE_PURE) {
    // DMS steady keepalive during AP/FSD: MCU sends 3x 0x3FD MUX1(bit43=1) per second
    // (+0/+170/+500 ms), so top up bit43=0 every 150 ms. Track last attempt timestamp
    // separately so transient bus hiccups never tight-loop periodicTxFail.
    static uint32_t r79DmsKeepaliveAttemptMs = 0u;
    if (runtime.state == R79_TX_STATE_ACTIVE && r79DmsControlActive()) {
      uint8_t dmsStock[8] = {};
      bool doKeepalive = false;
      portENTER_CRITICAL(&r79LabMux);
      if (r79LabStockValid && !r79RetryPending &&
          (uint32_t)(now - r79LabLastTxMs) >= 150u &&
          (uint32_t)(now - r79DmsKeepaliveAttemptMs) >= 150u) {
        memcpy(dmsStock, r79LabLastStockRaw, sizeof(dmsStock));
        r79DmsKeepaliveAttemptMs = now;
        doKeepalive = true;
      }
      portEXIT_CRITICAL(&r79LabMux);
      if (doKeepalive) {
        (void)r79LabTransmitOnce(dmsStock, now, R79LAB_TX_PERIODIC, nullptr, 0u);
      }
    }
    return;
  }
  if (!haveStock) return;
  (void)r79LabTransmitShadow(
      stock, R79LAB_TX_PERIODIC, hardDeadlineMs, expectedGeneration);
}

static bool r79DmsWorkPendingSnapshot() {
  bool pending;
  uint8_t mode;
  portENTER_CRITICAL(&r79LabMux);
  mode = r79ModeSanitizePure(r79TransportMode);
  pending = r79RetryPending ||
      (mode == R79_MODE_2_PURE
          ? r79Mode2DelayedState.pending : r79FixedQuietState.pending);
  portEXIT_CRITICAL(&r79LabMux);
  return pending;
}

static bool r79DmsOnlyTransmit(const twai_message_t &src) {
  if (src.data_length_code < 8u || readMuxID(src.data) != 1u ||
      !r79DmsControlActive() || canTxAdministrativeHold || !twaiReady) return false;
  twai_message_t out = src;
  out.flags = 0;
  if (!getBit(out.data, R79LAB_ENABLE_CABIN_CAMERA_BIT)) return false;
  const esp_err_t err = mux1DisplayTransmit(&out, canTxEpochSnapshot(), CAN_TX_FRESH_VH, false,
      (uint32_t)millis(), true);
  portENTER_CRITICAL(&r79LabMux);
  if (err == ESP_OK) r79DmsOnlyTxOk++; else r79DmsOnlyTxFail++;
  portEXIT_CRITICAL(&r79LabMux);
  return true;  // This stock clone was claimed even when enqueue failed.
}

static bool r79ProcessStockFrame(const twai_message_t &src, uint8_t mux,
                                 uint32_t nowMs) {
  bool r79Claimed = false;
  uint8_t mode;
  portENTER_CRITICAL(&r79LabMux);
  mode = r79ModeSanitizePure(r79TransportMode);
  portEXIT_CRITICAL(&r79LabMux);
  if (mode == R79_MODE_2_PURE) {
    if (mux == 1u) r79Claimed = r79Mode2FastEcho(src);
    r79Mode2ObserveStock(mux, nowMs);
  } else {
    r79FixedObserveStock(mux, nowMs);
    if (mux == 1u) r79Claimed = r79FixedFastEcho(src);
  }

  if (mux == 1u) {
    const bool r79WorkPending = r79DmsWorkPendingSnapshot();
    const R79DmsStockDispositionPure disposition =
        r79DmsStockDispositionPure(
            true, r79DmsControlActive(), r79Claimed, r79WorkPending);
    if (disposition == R79_DMS_STOCK_DMS_ONLY_PURE) {
      r79Claimed = r79DmsOnlyTransmit(src);
    } else if (disposition == R79_DMS_STOCK_NONE_PURE &&
               r79DmsControlActive() && r79WorkPending) {
      portENTER_CRITICAL(&r79LabMux);
      r79DmsOnlyBlockedByR79++;
      portEXIT_CRITICAL(&r79LabMux);
    }
  }
  return r79Claimed;
}

static void visionControlObserveBody(const struct CanFrame &src, uint32_t txEpoch,
                                 uint32_t receivedMs = (uint32_t)millis()) {
  if ((src.can_id & ~0x7FFu) != 0u || src.can_id != 0x3FDu ||
      src.can_dlc != 8u || readMuxID(src.data) != 1u ||
      !visionControlBusSupported(VISION_CONTROL_BODY_PURE)) return;
  const uint32_t displayGeneration = __atomic_load_n(&r79ApGateGeneration, __ATOMIC_ACQUIRE);
  visionControlCacheStock(VISION_CONTROL_BODY_PURE, src.data, txEpoch, receivedMs);
  if (!canTxBarrierMutex || xSemaphoreTake(canTxBarrierMutex, 0) != pdTRUE) return;
  struct CanFrame out = src;
  const bool generationValid = displayGeneration ==
      __atomic_load_n(&r79ApGateGeneration, __ATOMIC_ACQUIRE);
  const NativeATxResultReason ready = canTxAdministrativeHold ? NATIVE_A_TX_EPOCH_MISMATCH :
      !nativeAReady ? NATIVE_A_TX_NATIVE_A_NOT_READY : canTxBarrierState.epoch != txEpoch ? NATIVE_A_TX_EPOCH_MISMATCH :
      !canTxBarrierAllowsMaskedPure(canTxBarrierState, txEpoch, CAN_TX_FRESH_PARTY) ? NATIVE_A_TX_FRESH_MASK : NATIVE_A_TX_OK;
  if (generationValid && ready == NATIVE_A_TX_OK &&
      (uint32_t)((uint32_t)millis() - receivedMs) <= VISION_CONTROL_FRESH_MS_PURE &&
      visionControlBusSupported(VISION_CONTROL_BODY_PURE)) {
    const bool visionChanged = visionControlApplyFinal(out.data, VISION_CONTROL_BODY_PURE);
    if (!visionChanged) { xSemaphoreGive(canTxBarrierMutex); return; }
    const esp_err_t result = p4CanSendFrame(&out);
    const bool ok = result == ESP_OK;
    visionControlRecordTx(visionChanged, VISION_CONTROL_BODY_PURE, ok);
    canATraceRecordTx(&out, ok ? NATIVE_A_TX_OK : NATIVE_A_TX_SEND_ERROR, result, CAN_TX_TRACE_SOURCE_DEFAULT);

  }
  xSemaphoreGive(canTxBarrierMutex);
}

static void visionControlObserveStock(const twai_message_t &src, uint32_t txEpoch,
                                  bool stockClaimed,
                                  uint32_t receivedMs = (uint32_t)millis()) {
  if (src.extd || src.rtr || src.identifier != 0x3FDu || src.data_length_code != 8u || readMuxID(src.data) != 1u) return;
  if (stockClaimed || r79DmsWorkPendingSnapshot()) return;
  (void)mux1DisplayTransmit(&src, txEpoch, CAN_TX_FRESH_VH, true, receivedMs);
}



// Mode 2 mirrors the V14 MUX1 payload policy without vehicle-version detection.
// It is deliberately a single zero-wait attempt: no queue flush, retry schedule,
// bit18 override, or LAB bit43 overlay is allowed here.
static bool r79Mode2FastEcho(const twai_message_t &src) {
  if (src.data_length_code < 8 || readMuxID(src.data) != 1u) return false;
  const uint32_t apGeneration = r79ApGateGenerationSnapshot();
  const uint32_t now = (uint32_t)millis();
  if (!r79FastReactiveGateOpen()) return false;

  twai_message_t out = {};
  out.identifier = 0x3FD;
  out.data_length_code = 8;
  out.flags = 0;
  memcpy(out.data, src.data, 8);
  (void)r79Mode2ApplyBitsPure(out.data, false);

  const esp_err_t err = r79ApGateTransmitGuarded(&out, 0u, apGeneration);
  portENTER_CRITICAL(&r79LabMux);
  r79FastEchoAttempts++;
  if (err == ESP_OK) r79FastEchoTxOk++; else r79FastEchoTxFail++;
  portEXIT_CRITICAL(&r79LabMux);
  r79LabRecordTxResult(err == ESP_OK, out, R79LAB_TX_IMMEDIATE);
  r79FastReactiveRecordTxState(err, now);
  // A zero-wait Mode 2 attempt still owns the stock generation on failure.
  return true;
}

static void r79Mode2ObserveStock(uint8_t mux, uint32_t nowMs) {
  portENTER_CRITICAL(&r79LabMux);
  const R79Mode2ObserveResultPure result = r79Mode2ObserveStockPure(
      r79Mode2DelayedState, mux, nowMs, r79Mode2ReinjectEnabled,
      r79Mode2DelayMs);
  if (result.armed) r79QuietArmCount++;
  portEXIT_CRITICAL(&r79LabMux);
}

static void r79Mode2Tick() {
  const uint32_t apGeneration = r79ApGateGenerationSnapshot();
  const uint32_t now = (uint32_t)millis();
  const R79RuntimeStatus runtime = r79RuntimeStatusSnapshot(now);
  uint8_t stock[8] = {};
  bool haveStock = false;
  R79Mode2DelayedActionPure action;
  portENTER_CRITICAL(&r79LabMux);
  action = r79Mode2DelayedStepPure(
      r79Mode2DelayedState, now, runtime.state == R79_TX_STATE_ACTIVE);
  if (action == R79_MODE2_DELAY_FIRE_PURE) {
    haveStock = r79LabStockValid;
    if (haveStock) memcpy(stock, r79LabLastStockRaw, sizeof(stock));
    r79QuietFireCount++;
  } else if (action == R79_MODE2_DELAY_DISALLOWED_PURE) {
    r79QuietGuardSkip++;
  }
  portEXIT_CRITICAL(&r79LabMux);
  if (action != R79_MODE2_DELAY_FIRE_PURE || !haveStock) return;

  twai_message_t out = {};
  out.identifier = 0x3FD;
  out.data_length_code = 8;
  out.flags = 0;
  memcpy(out.data, stock, 8);
  if (readMuxID(out.data) != 1u) return;
  (void)r79Mode2ApplyBitsPure(out.data, false);
  const esp_err_t err = r79ApGateTransmitGuarded(&out, 0u, apGeneration);
  r79LabRecordTxResult(err == ESP_OK, out, R79LAB_TX_PERIODIC);
  r79FastReactiveRecordTxState(err, now);
}

static void r79TransportTick() {
  uint8_t mode;
  portENTER_CRITICAL(&r79LabMux);
  mode = r79ModeSanitizePure(r79TransportMode);
  portEXIT_CRITICAL(&r79LabMux);
  if (mode == R79_MODE_2_PURE) r79Mode2Tick();
  else r79FixedTick();
}

// A native relevant-boundary check permits periodic work despite unrelated
// RX backlog. Until ready, preserve quiet/retry reservations and service only
// immediate recovery; native admission and hardware load recheck the boundary.
static void r79TransportSliceTick(bool allowPeriodic) {
  if (allowPeriodic) { r79TransportTick(); return; }
  portENTER_CRITICAL(&r79LabMux);
  const bool immediate = r79RetryPending &&
      r79RetryOriginKind == R79LAB_TX_IMMEDIATE;
  portEXIT_CRITICAL(&r79LabMux);
  if (immediate) r79LabRetryTick();
}

static bool featureConfigNvsReadOk = true;
static bool featureCfgReadOk = true;
static bool r79CfgReadOk = true;

struct FeatureCfgSnapshot {
  bool lab, apDrive;
  uint8_t regen;
  bool rightScroll;
  uint16_t rightInterval;
  uint8_t rightPattern;
  bool tsl9Periodic;
  uint16_t tsl9Interval;
};
static FeatureCfgSnapshot featureCfgRuntimeSnapshot() {
  FeatureCfgSnapshot out = {labMenuEnabled, apDriveProfileEnabled, apDriveProfileRegenRaw,
      false, 0u, 0u, false, 0u};
  portENTER_CRITICAL(&nagRightScrollMux);
  out.rightScroll = nagTorqueRightScrollEnabled;
  out.rightInterval = nagTorqueRightScrollIntervalSeconds;
  out.rightPattern = nagTorqueRightScrollPattern;
  out.tsl9Periodic = nagTsl9RightPeriodicEnabled;
  out.tsl9Interval = nagTsl9RightPeriodicIntervalSeconds;
  portEXIT_CRITICAL(&nagRightScrollMux);
  return out;
}
static void featureCfgRuntimeRestore(const FeatureCfgSnapshot &value) {
  labMenuEnabled = value.lab;
  portENTER_CRITICAL(&stateMux);
  apDriveProfileEnabled = value.apDrive; apDriveProfileRegenRaw = value.regen;
  portEXIT_CRITICAL(&stateMux);
  portENTER_CRITICAL(&nagRightScrollMux);
  nagTorqueRightScrollEnabled = value.rightScroll;
  nagTorqueRightScrollIntervalSeconds = value.rightInterval;
  nagTorqueRightScrollPattern = value.rightPattern;
  nagTsl9RightPeriodicEnabled = value.tsl9Periodic;
  nagTsl9RightPeriodicIntervalSeconds = apRightScrollIntervalSanitizePure(value.tsl9Interval);
  portEXIT_CRITICAL(&nagRightScrollMux);
}

static NagScrollStoredSnapshot nagScrollRuntimeSnapshot() {
  portENTER_CRITICAL(&nagRightScrollMux);
  const NagScrollStoredSnapshot value = {nagTorqueRightScrollEnabled,
      nagTorqueRightScrollIntervalSeconds, nagTorqueRightScrollPattern,
      nagTsl9RightPeriodicEnabled, nagTsl9RightPeriodicIntervalSeconds};
  portEXIT_CRITICAL(&nagRightScrollMux);
  return value;
}
static void nagScrollRuntimeRestore(const NagScrollStoredSnapshot &value) {
  portENTER_CRITICAL(&nagRightScrollMux);
  nagTorqueRightScrollEnabled = value.torqueEnabled;
  nagTorqueRightScrollIntervalSeconds = apRightScrollIntervalSanitizePure(value.torqueInterval);
  nagTorqueRightScrollPattern = nagRightScrollPatternSanitize(value.torquePattern);
  nagTsl9RightPeriodicEnabled = value.tsl9Enabled;
  nagTsl9RightPeriodicIntervalSeconds = apRightScrollIntervalSanitizePure(value.tsl9Interval);
  portEXIT_CRITICAL(&nagRightScrollMux);
}

static uint16_t featureNvsU16(const uint8_t *bytes) {
  return (uint16_t)(bytes[0] | ((uint16_t)bytes[1] << 8u));
}

// S3XY direct turn-signal and AP lane-change actions on 2024 Model Y stalk (0x249 BODY CAN A).
static bool requestTurnSignalPulseFromButton(uint8_t dir) {
  if (dir != 1 && dir != 2) return false;
  const uint32_t now = (uint32_t)millis();
  portENTER_CRITICAL(&blinkAMux);
  const bool ok = blinkerLegacyStartLocked(dir, BLINKER_TX_SOURCE_S3XY_PURE, now);
  portEXIT_CRITICAL(&blinkAMux);
  return ok;
}

static bool requestApLaneChangeFromButton(uint8_t dir) {
  if (dir != 1 && dir != 2) return false;
  const uint32_t now = (uint32_t)millis();
  portENTER_CRITICAL(&blinkAMux);
  const bool ok = blinkerLegacyStartLocked(dir, BLINKER_TX_SOURCE_S3XY_AP_PURE, now);
  portEXIT_CRITICAL(&blinkAMux);
  return ok;
}

#include "../comfort/service_settings.h"

// ═══════════════════════════════════════════════════════════════
// NVS schema migration
// Keep obsolete-key cleanup one-shot instead of repeating remove() calls on every boot.
// Schema 1 retires legacy Summon/R79 keys and canonicalizes S3XY 3D49 identity as raw bN bytes.
// Schema 2 separates production ULC policy from the LAB-only 0x293 experiment.
// Schema 3 promotes the fixed R79 bit18 policy and timing values to production.
// ═══════════════════════════════════════════════════════════════
static constexpr uint16_t NVS_SCHEMA_ULC = 2;
static constexpr uint16_t NVS_SCHEMA_CURRENT = 3;
static uint16_t nvsSchemaVersion = 0;
static uint16_t nvsSchemaBootVersion = 0;

static void nvsSchemaRead() {
  CheckedPreferences p;
  uint16_t version = 0;
  featureConfigNvsReadOk = p.begin("p4meta", true);
  if (featureConfigNvsReadOk) {
    version = p.getUShort("schema", 0u);
    featureConfigNvsReadOk = p.ok(); p.end();
  }
  nvsSchemaVersion = version;
  nvsSchemaBootVersion = version;
}

static void nvsSchemaFinalize() {
  if (!featureConfigNvsReadOk) return;
  if (nvsSchemaBootVersion >= 1) return;

  bool ok = true;
  Preferences p;
  if (p.begin("summon", false)) {
    P4_CAN_DIAG_NVS_WRITE(1, p.remove("en"));
    P4_CAN_DIAG_NVS_WRITE(1, p.remove("logic"));
    P4_CAN_DIAG_NVS_WRITE(1, p.remove("tlrst"));
    P4_CAN_DIAG_NVS_WRITE(1, p.remove("ulcbs"));
    P4_CAN_DIAG_NVS_WRITE(1, p.remove("ulcsp"));
    // Keep blkDly17 until the new schema marker is committed. If the marker
    // write fails, the legacy delay migration remains idempotent on next boot.
    p.end();
  } else {
    ok = false;
  }

  if (p.begin("r79lab", false)) {
    P4_CAN_DIAG_NVS_WRITE(1, p.remove("parkInj"));
    P4_CAN_DIAG_NVS_WRITE(1, p.remove("apply"));
    P4_CAN_DIAG_NVS_WRITE(1, p.remove("hard47"));
    p.end();
  } else {
    ok = false;
  }

  if (!s3xyFinalizeLegacyKeys()) ok = false;

  if (!ok) {
    P4CAN_SERIAL_PRINTLN("NVS schema migration incomplete; will retry next boot");
    return;
  }

  bool markerReady = nvsSchemaVersion >= 1;
  if (!markerReady && p.begin("p4meta", false)) {
    const size_t written = P4_CAN_DIAG_NVS_WRITE(1, p.putUShort("schema", 1));
    p.end();
    markerReady = written > 0;
    if (markerReady) nvsSchemaVersion = 1;
  }
  if (markerReady) {
    Preferences cleanup;
    if (cleanup.begin("summon", false)) {
      P4_CAN_DIAG_NVS_WRITE(1, cleanup.remove("blkDly17"));
      cleanup.end();
    }
    P4CAN_SERIAL_PRINTLN("NVS schema 1 cleanup complete");
    return;
  }
  P4CAN_SERIAL_PRINTLN("NVS schema marker write failed; will retry next boot");
}

// Called by the serialized web settings owner (or startup before CAN tasks).
// Persist outside the TX barrier; only publish runtime state under that barrier.
static bool featureBoolPersist(const char *key, bool enabled) {
    Preferences p;
    if (!p.begin("features", false)) return false;
    const bool saved = P4_CAN_DIAG_NVS_WRITE(1, p.putBool(key, enabled)) > 0u;
    p.end();
    return saved;
}

static bool featureU8Persist(const char *key, uint8_t value) {
    Preferences p;
    if (!p.begin("features", false)) return false;
    const bool saved = P4_CAN_DIAG_NVS_WRITE(1, p.putUChar(key, value)) > 0u;
    p.end();
    return saved;
}

static bool driverMonitoringControlApply(bool enabled) {
    if (!canTxBarrierMutex) return false;
    const bool saved = featureBoolPersist("dmsDisable", enabled);
    if (!saved) return false;
    if (xSemaphoreTake(canTxBarrierMutex, portMAX_DELAY) != pdTRUE) return false;
    if (saved) {
        portENTER_CRITICAL(&driverMonitoringControlMux);
        driverMonitoringDisableEnabled = enabled;
        portEXIT_CRITICAL(&driverMonitoringControlMux);
    }
    xSemaphoreGive(canTxBarrierMutex);
    return saved;
}

static bool driverMonitoringDelayApply(uint8_t delaySec) {
    if (!canTxBarrierMutex) return false;
    const uint8_t sanitized = driverMonitoringDelaySanitizePure((int32_t)delaySec);
    const bool saved = featureU8Persist("dmsDelaySec", sanitized);
    if (!saved) return false;
    if (xSemaphoreTake(canTxBarrierMutex, portMAX_DELAY) != pdTRUE) return false;
    portENTER_CRITICAL(&driverMonitoringControlMux);
    driverMonitoringDelaySec = sanitized;
    portEXIT_CRITICAL(&driverMonitoringControlMux);
    xSemaphoreGive(canTxBarrierMutex);
    return true;
}

static bool isaSuppressionControlApply(bool enabled) {
    if (!canTxBarrierMutex) return false;
    const bool saved = featureBoolPersist("isaSuppress", enabled);
    if (!saved) return false;
    if (xSemaphoreTake(canTxBarrierMutex, portMAX_DELAY) != pdTRUE) return false;
    if (saved) {
        portENTER_CRITICAL(&isaSuppressionControlMux);
        if (isaSuppressionEnabled != enabled) {
          isaSuppressionEnabled = enabled;
          __atomic_add_fetch(
              &isaSuppressionGeneration, 1u, __ATOMIC_ACQ_REL);
        }
        portEXIT_CRITICAL(&isaSuppressionControlMux);
    }
    xSemaphoreGive(canTxBarrierMutex);
    return saved;
}

static bool summonRangeControlApply(bool enabled) {
    if (!canTxBarrierMutex) return false;
    const bool saved = featureBoolPersist("sruUnlock", enabled);
    if (!saved) return false;
    if (xSemaphoreTake(canTxBarrierMutex, portMAX_DELAY) != pdTRUE) return false;
    portENTER_CRITICAL(&summonRangeMux);
    summonRangeEnabled = enabled;
    portEXIT_CRITICAL(&summonRangeMux);
    xSemaphoreGive(canTxBarrierMutex);
    return true;
}

static void featureCfgLoad() {
    CheckedPreferences prefs;
    const bool featuresOpened = prefs.begin("features", true);
    uint8_t bytes[14] = {}; bool found = false;
    if (!featuresOpened || !nvsCheckedReadBlob("features", "cfg3282", bytes, sizeof(bytes), found) ||
        (found && bytes[0] != 1u)) { featureCfgReadOk = false; return; }
    const bool storedLab = found ? bytes[1] != 0u : prefs.getBool("lab", false);
    const bool hasDriverMonitoringControl =
        featuresOpened && prefs.isKey("dmsDisable");
    const bool persistedDriverMonitoringControl =
        featuresOpened && prefs.getBool("dmsDisable", false);
    const uint8_t persistedDriverMonitoringDelaySec =
        featuresOpened ? prefs.getUChar("dmsDelaySec", 0u) : 0u;
    const bool legacyFeatureDriverMonitoringControl =
        featuresOpened && prefs.getBool("dmsNag43", false);
    const bool hasIsaSuppressionControl =
        featuresOpened && prefs.isKey("isaSuppress");
    const bool persistedIsaSuppressionControl =
        featuresOpened && prefs.getBool("isaSuppress", false);
    const bool persistedSummonRange =
        featuresOpened && prefs.getBool("sruUnlock", false);
    const bool persistedApDriveProfile = found ? bytes[5] != 0u : prefs.getBool("apDrive", false);
    const uint8_t persistedApRegen = found ? bytes[6] : prefs.getUChar("apRegen", AP_DRIVE_REGEN_REDUCED_RAW);
    const bool persistedRightScroll = found ? bytes[7] != 0u : prefs.getBool("rsEnabled", false);
    const uint16_t persistedRightScrollInterval = found ? featureNvsU16(bytes + 8u) : prefs.getUShort(
        "rsInterval", AP_RIGHT_SCROLL_DEFAULT_INTERVAL_S_PURE);
    const uint8_t persistedRightScrollPattern = found ? bytes[10] : prefs.getUChar(
        "rsPattern", NAG_RIGHT_SCROLL_PATTERN_DEFAULT);
    const bool persistedTsl9Periodic = found ? bytes[11] != 0u : prefs.getBool("tsl9RsEn", false);
    const uint16_t persistedTsl9Interval = found ? featureNvsU16(bytes + 12u) : prefs.getUShort(
        "tsl9RsInt", AP_RIGHT_SCROLL_DEFAULT_INTERVAL_S_PURE);
    const bool storedS3xyFeat = prefs.getBool("s3xyFeat", false);
    featureCfgReadOk = prefs.ok();
    prefs.end();
    if (!featureCfgReadOk) return;
    labMenuEnabled = storedLab;
    s3xyFeatureEnabled = storedS3xyFeat;
    apDriveProfileEnabled = persistedApDriveProfile;
    apDriveProfileRegenRaw = apDriveRegenRawSelectablePure(persistedApRegen) ? persistedApRegen : AP_DRIVE_REGEN_REDUCED_RAW;
    portENTER_CRITICAL(&nagRightScrollMux);
    nagTorqueRightScrollEnabled = persistedRightScroll;
    nagTorqueRightScrollIntervalSeconds =
        apRightScrollIntervalSanitizePure(persistedRightScrollInterval);
    nagTorqueRightScrollPattern =
        nagRightScrollPatternSanitize(persistedRightScrollPattern);
    nagTsl9RightPeriodicEnabled = persistedTsl9Periodic;
    nagTsl9RightPeriodicIntervalSeconds =
        apRightScrollIntervalSanitizePure(persistedTsl9Interval);
    portEXIT_CRITICAL(&nagRightScrollMux);
    portENTER_CRITICAL(&driverMonitoringControlMux);
    driverMonitoringDelaySec = driverMonitoringDelaySanitizePure(
        (int32_t)persistedDriverMonitoringDelaySec);
    portEXIT_CRITICAL(&driverMonitoringControlMux);
    if (hasDriverMonitoringControl) {
      portENTER_CRITICAL(&driverMonitoringControlMux);
      driverMonitoringDisableEnabled = persistedDriverMonitoringControl;
      portEXIT_CRITICAL(&driverMonitoringControlMux);
    } else {
      bool migrated = legacyFeatureDriverMonitoringControl;
      CheckedPreferences oldNag;
      if (oldNag.begin("nag", true)) {
        migrated = oldNag.getBool("dms43", migrated);
        const bool readOk = oldNag.ok();
        oldNag.end();
        if (!readOk) { featureCfgReadOk = false; return; }
        (void)driverMonitoringControlApply(migrated);
      }
    }
    if (hasIsaSuppressionControl) {
      portENTER_CRITICAL(&isaSuppressionControlMux);
      isaSuppressionEnabled = persistedIsaSuppressionControl;
      portEXIT_CRITICAL(&isaSuppressionControlMux);
    } else {
      CheckedPreferences oldNag;
      if (!oldNag.begin("nag", true)) return;
      const bool migrated = oldNag.getBool("tsl9isa", false);
      const bool readOk = oldNag.ok();
      oldNag.end();
      if (!readOk) { featureCfgReadOk = false; return; }
      (void)isaSuppressionControlApply(migrated);
    }
    portENTER_CRITICAL(&summonRangeMux);
    summonRangeEnabled = persistedSummonRange;
    portEXIT_CRITICAL(&summonRangeMux);
}

static bool featureCfgPersistCandidate(const FeatureCfgSnapshot &v) {
  if (!featureConfigNvsReadOk || !featureCfgReadOk) return false;
  const uint16_t interval = apRightScrollIntervalSanitizePure(v.rightInterval);
  const uint16_t tsl9Interval = apRightScrollIntervalSanitizePure(v.tsl9Interval);
  const uint8_t bytes[14] = {1u, (uint8_t)v.lab,
      0u, 0u, 0u,
      (uint8_t)v.apDrive,
      apDriveRegenRawSelectablePure(v.regen) ? v.regen : AP_DRIVE_REGEN_REDUCED_RAW,
      (uint8_t)v.rightScroll, (uint8_t)interval, (uint8_t)(interval >> 8u),
      nagRightScrollPatternSanitize(v.rightPattern), (uint8_t)v.tsl9Periodic,
      (uint8_t)tsl9Interval, (uint8_t)(tsl9Interval >> 8u)};
  return nvsCheckedWriteBlob("features", "cfg3282", bytes, sizeof(bytes));
}

static bool featureCfgPersistLab(bool enabled) {
  FeatureCfgSnapshot candidate = featureCfgRuntimeSnapshot();
  candidate.lab = enabled;
  return featureCfgPersistCandidate(candidate);
}

static bool featureCfgSave() {
  return featureCfgPersistCandidate(featureCfgRuntimeSnapshot());
}

static void r79CfgLoad() {
  CheckedPreferences prefs;
  uint8_t bytes[10] = {}; bool found = false;
  if (!prefs.begin("r79", true) ||
      !nvsCheckedReadBlob("r79", "cfg3282", bytes, sizeof(bytes), found) ||
      (found && bytes[0] != 1u)) { r79CfgReadOk = false; return; }
  const uint32_t apPacked = prefs.getUInt("apctl", 2u << 8);
  const uint8_t stored = found ? bytes[1] : prefs.getUChar("bit18", R79_BIT18_DEFAULT_PURE);
  // bytes[2] is the transport mode (1 = quiet fixed, 2 = delayed Mode 2);
  // older blobs stored a fixed 1 there and bytes[7..9] were reserved zeros.
  const uint8_t storedMode = found ? bytes[2] : prefs.getUChar(
      "mode", R79_MODE_DEFAULT_PURE);
  const uint8_t storedMode1Wait = found ? bytes[3] : prefs.getUChar(
      "m1wait", R79_MODE1_WAIT_DEFAULT_PURE);
  const bool storedMode1Reinject = found ? bytes[4] != 0u : prefs.getBool("m1re", true);
  const uint16_t storedMode1Delay = found ? featureNvsU16(bytes + 5u) : prefs.getUShort(
      "m1delay", R79_FIXED_QUIET_DELAY_MS_PURE);
  const bool mode2NeverUsed = found && storedMode == R79_MODE_DEFAULT_PURE &&
      bytes[7] == 0u && bytes[8] == 0u && bytes[9] == 0u;
  const bool storedMode2Reinject = found ? (mode2NeverUsed || bytes[7] != 0u)
      : prefs.getBool("m2re", true);
  const uint16_t storedMode2Delay = found
      ? (mode2NeverUsed ? R79_MODE2_DELAY_DEFAULT_MS_PURE
                        : featureNvsU16(bytes + 8u))
      : prefs.getUShort("m2delay", R79_MODE2_DELAY_DEFAULT_MS_PURE);
  r79CfgReadOk = prefs.ok(); prefs.end();
  if (!r79CfgReadOk) return;
  R79ApGateConfigPure apConfig = {
      (apPacked & 1u) != 0u, (uint8_t)((apPacked >> 1) & 1u),
      (uint8_t)((apPacked >> 8) & 0xFFu), (apPacked & 4u) != 0u};
  if ((apPacked & ~0xFF07u) || apConfig.delaySeconds < 2u || apConfig.delaySeconds > 10u)
    apConfig = {false, R79_AP_GATE_BLOCK_PURE, 2u};
  portENTER_CRITICAL(&stateMux);
  r79ApGateConfig = apConfig;
  r79ApGateSession = {};
  portEXIT_CRITICAL(&stateMux);
  portENTER_CRITICAL(&r79LabMux);
  r79Bit18Policy = r79Bit18PolicySanitizePure(stored);
  r79Mode1TxWaitMode = r79Mode1WaitModeSanitizePure(storedMode1Wait);
  r79Mode1ReinjectEnabled = storedMode1Reinject;
  r79Mode1DelayMs = r79FixedQuietDelaySanitizePure(storedMode1Delay);
  r79TransportMode = r79ModeSanitizePure(storedMode);
  r79Mode2ReinjectEnabled = storedMode2Reinject;
  r79Mode2DelayMs = r79Mode2DelaySanitizePure(storedMode2Delay);
  r79FixedQuietState = {};
  r79Mode2DelayedState = {};
  r79RetryPending = false;
  r79RetryIndex = 0;
  r79RetryOriginKind = R79LAB_TX_NONE;
  r79RetryDueMs = 0;
  r79RetryGeneration = 0u;
  r79RetryApOnly = false;
  r79RetryApGeneration = 0u;
  portEXIT_CRITICAL(&r79LabMux);
}

// Save one scalar first; a failed NVS write leaves live behavior untouched.
// Web handlers are serialized. Publish under the same barrier as final R79 TX.
static bool r79ApControlApply(const R79ApGateConfigPure &next) {
  if (next.mode > 1u || next.delaySeconds < 2u || next.delaySeconds > 10u ||
      !canTxBarrierMutex) return false;
  portENTER_CRITICAL(&stateMux);
  const bool unchanged = r79ApGateConfig.enabled == next.enabled &&
      r79ApGateConfig.mode == next.mode && r79ApGateConfig.delaySeconds == next.delaySeconds &&
      r79ApGateConfig.allowManualDriving == next.allowManualDriving;
  portEXIT_CRITICAL(&stateMux);
  if (unchanged) return true;
  Preferences p;
  if (!p.begin("r79", false)) return false;
  const uint32_t packed = (next.enabled ? 1u : 0u) | ((uint32_t)next.mode << 1) |
      ((next.allowManualDriving ? 1u : 0u) << 2) | ((uint32_t)next.delaySeconds << 8);
  const bool saved = P4_CAN_DIAG_NVS_WRITE(1, p.putUInt("apctl", packed)) == sizeof(uint32_t);
  p.end();
  if (!saved) return false;
  if (xSemaphoreTake(canTxBarrierMutex, portMAX_DELAY) != pdTRUE) return false;
  portENTER_CRITICAL(&stateMux);
  r79ApGateConfig = next;
  r79ApGateSession = {};
  __atomic_add_fetch(&r79ApGateGeneration, 1u, __ATOMIC_ACQ_REL);
  updateR79ManualSuppressionLocked((uint32_t)millis(), true);
  portEXIT_CRITICAL(&stateMux);
  // Old periodic/retry descriptors never cross a configuration boundary.
  portENTER_CRITICAL(&r79LabMux);
  r79FixedQuietState = {};
  r79RetryPending = false;
  r79RetryIndex = 0u;
  r79RetryOriginKind = R79LAB_TX_NONE;
  r79RetryDueMs = 0u;
  r79RetryGeneration = 0u;
  r79RetryApOnly = false;
  r79RetryApGeneration = 0u;
  portEXIT_CRITICAL(&r79LabMux);
  __atomic_add_fetch(&r79Mode1PostMux2Generation, 1u, __ATOMIC_ACQ_REL);
  xSemaphoreGive(canTxBarrierMutex);
  return true;
}

struct R79CfgSnapshot {
  uint8_t bit18, mode, wait;
  bool reinject1;
  uint16_t delay1;
  bool reinject2;
  uint16_t delay2;
};
static R79CfgSnapshot r79CfgRuntimeSnapshot() {
  portENTER_CRITICAL(&r79LabMux);
  const R79CfgSnapshot value = {r79Bit18Policy, r79TransportMode,
      r79Mode1TxWaitMode, r79Mode1ReinjectEnabled, r79Mode1DelayMs,
      r79Mode2ReinjectEnabled, r79Mode2DelayMs};
  portEXIT_CRITICAL(&r79LabMux);
  return value;
}
static void r79CfgRuntimeRestore(const R79CfgSnapshot &value) {
  portENTER_CRITICAL(&r79LabMux);
  r79Bit18Policy = value.bit18; r79TransportMode = value.mode;
  r79Mode1TxWaitMode = value.wait; r79Mode1ReinjectEnabled = value.reinject1;
  r79Mode1DelayMs = value.delay1; r79Mode2ReinjectEnabled = value.reinject2;
  r79Mode2DelayMs = value.delay2;
  r79Mode2DelayedState = {};
  portEXIT_CRITICAL(&r79LabMux);
}

static bool r79CfgPersistCandidate(const R79CfgSnapshot &value) {
  if (!featureConfigNvsReadOk || !r79CfgReadOk) return false;
  const uint16_t d1 = r79FixedQuietDelaySanitizePure(value.delay1);
  const uint16_t d2 = r79Mode2DelaySanitizePure(value.delay2);
  const uint8_t bytes[10] = {1u, r79Bit18PolicySanitizePure(value.bit18),
      r79ModeSanitizePure(value.mode), r79Mode1WaitModeSanitizePure(value.wait),
      (uint8_t)value.reinject1, (uint8_t)d1, (uint8_t)(d1 >> 8u),
      (uint8_t)value.reinject2, (uint8_t)d2, (uint8_t)(d2 >> 8u)};
  return nvsCheckedWriteBlob("r79", "cfg3282", bytes, sizeof(bytes));
}
static bool r79CfgSave() {
  return r79CfgPersistCandidate(r79CfgRuntimeSnapshot());
}



// ═══════════════════════════════════════════════════════════════
// OTA UPDATE
// ═══════════════════════════════════════════════════════════════

static volatile bool     otaInProgress = false;
static volatile bool     otaSuccess    = false;
static volatile bool     otaError      = false;
static volatile uint32_t otaBytes      = 0;
static volatile uint32_t otaTotal      = 0;
static char              otaErrMsg[64] = "";
static const char       *otaStage = "idle";
static uint8_t           otaUpdateError = 0;
static uint32_t          otaAttempt = 0;
static bool              otaUploadEnded = false;

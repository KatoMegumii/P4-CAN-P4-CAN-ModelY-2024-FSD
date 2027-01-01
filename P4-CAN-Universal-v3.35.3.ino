// P4-CAN Model Y 2024 HW4.0 FSD Custom Edition (based on v3.35.3)

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <nvs_flash.h>
#include <esp_system.h>
#include <esp_heap_caps.h>
#include <freertos/semphr.h>
#include <Update.h>
#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>
#include <BLEClient.h>
#include <BLESecurity.h>
#if defined(CONFIG_BLUEDROID_ENABLED)
#include <esp_gap_ble_api.h>
#elif defined(CONFIG_NIMBLE_ENABLED)
#include <host/ble_gap.h>
#include <host/ble_store.h>
#include <nimble/nimble_port.h>
#endif
#include "driver/twai.h"
#include "src/board/pin_config.h"

#ifndef P4CAN_SERIAL_DIAGNOSTICS
#define P4CAN_SERIAL_DIAGNOSTICS 0
#endif
#include "src/board/serial_diag.h"
#if P4CAN_SERIAL_DIAGNOSTICS
#error "USB CAN logger requires diagnostics disabled to preserve protocol framing"
#endif
#if !ARDUINO_USB_MODE || !ARDUINO_USB_CDC_ON_BOOT
#error "USB CAN logger requires Hardware CDC and JTAG with CDC on boot"
#endif
#include "src/web/index_html.h"
#include "src/web/lab_fonts.h"
#include "src/web/dashboard_icon.h"
#include "src/can/p4_twai_diag.h"
#include "src/can/p4_twai_error_decode_pure.h"
#include "src/can/can_error_hooks.h"
#include "src/core/vehicle_profile.h"
#include "src/diag/r79_timing_capture.h"
#define P4_R79_TIMING_GATE_REJECTED(bus, frame, wait, result) p4R79TimingGateRejected(bus, frame, wait, result)
#define P4_R79_TIMING_GATE_REASON(bus, frame, wait, result, reason) p4R79TimingGateRejected(bus, frame, wait, result, reason, p4CanReadinessMask())
#define P4_R79_TIMING_RX(bus, frame) p4R79TimingRx(bus, frame)
#define P4_R79_TIMING_TX_BEGIN(bus, frame, wait) p4R79TimingTxBegin(bus, frame, wait, p4CanReadinessMask())
#define P4_R79_TIMING_TX_END(token, frame, result, called) p4R79TimingTxEnd(token, frame, result, called)
#include "src/can/p4_can.h"
#include "src/board/can_gpio_runtime.h"
#include "src/diag/r79_timing_driver.h"
#include "esp32-hal-hosted.h"
#include "src/board/p4_network.h"
#include "src/board/p4_uplink.h"
#include "src/fsd/summon_state_pure.h"
#include "src/fsd/stalk_tx_pure.h"
#include "src/core/runtime_gate_pure.h"
#include "src/can/can_task_diagnostics_pure.h"
#include "src/diag/can_research_capture_pure.h"
#include "src/core/das_status_pure.h"
#include "src/core/ap_display_hold_pure.h"
#include "src/fsd/mode_h_pure.h"
#include "src/fsd/pedal_map_session_pure.h"
#include "src/can/can_busoff_persistence_pure.h"
#include "src/core/nvs_keep_ble_reset_pure.h"
#include "src/fsd/tsl9_input_scheduler_pure.h"
#include "src/comfort/preheat_pure.h"
#include "src/diag/driver_monitor_capture_pure.h"
#include "src/fsd/r79_fixed_policy_pure.h"
#include "src/fsd/r79_dms_composition_pure.h"
#include "src/fsd/tsl9_hands_on_0x399_pure.h"
#include "src/core/fixed_point_pure.h"
#include "src/core/text_format_arduino.h"
#include "src/core/json_writer_arduino.h"
#include "src/comfort/feifan_battery.h"    // BMS 只读解析（首页电池卡数据源）
#include "src/comfort/feifan_body_state.h" // 车身门盖/转向角只读解析

#define FW_VERSION "v3.35.3-MY24-HW4-FSD"

#include "src/core/p4can_core_state.h"
#include "src/core/p4can_forward.h"
#include "src/can/can_usb_logger.h"
#include "src/diag/can_research_capture.h"
#include "src/diag/driver_monitor_capture.h"
#include "src/comfort/s3xy_ble.h"
#include "src/can/can_core.h"
#include "src/can/can_busoff_persistence.h"
#include "src/core/vehicle_logic.h"
#include "src/automatic_shift/gear_shift_runtime.h"
#include "src/lighting/lighting_runtime.h"
#include "src/fsd/mpp_speed_limit_runtime.h"
#include "src/comfort/seat_memory.h"
#include "src/comfort/preheat_runtime.h"
#include "src/web/web_api.h"
#include "src/can/can_runtime.h"
#include "src/can/can_usb_logger_task.h"

void setup() {
#ifdef ONBOARD_RGB_LED_PIN
  rgbLedWrite(ONBOARD_RGB_LED_PIN, 0, 0, 0);
  delay(2);
  rgbLedWrite(ONBOARD_RGB_LED_PIN, 0, 0, 0);
  delay(1);
  pinMode(ONBOARD_RGB_LED_PIN, OUTPUT);
  digitalWrite(ONBOARD_RGB_LED_PIN, LOW);
#endif
  const uint32_t diagnosticBootId = esp_random();
  p4TwaiDiagInit(diagnosticBootId);
  canDiagInit(diagnosticBootId);
  bootTime = millis();
  Serial.begin(115200);
  delay(300);
  if (!p4NetworkPrepare())
    Serial.println("[P4-CAN WiFi] HOSTED_PINS_FAILED: WiFi/BLE initialization blocked");
  canUsbLoadMode();
  setCanTxAdministrativeHold(false);
  delay(100);

  rtcBootCount++;
#if P4CAN_SERIAL_DIAGNOSTICS
  esp_reset_reason_t reset_reason = esp_reset_reason();
  Serial.printf("\n=== P4-CAN Model Y 2024 HW4.0 FSD BOOT ===\n");
  Serial.printf("Reset reason: %d (%s)\n", reset_reason, resetReasonName(reset_reason));
  Serial.printf("RTC boot count: %lu\n", (unsigned long)rtcBootCount);
  if (reset_reason == ESP_RST_BROWNOUT) {
    Serial.println("WARNING: Brownout detected!");
  }
  Serial.printf("IDF version: %s\n", esp_get_idf_version());
#endif

  esp_err_t err = nvs_flash_init();
  if (err != ESP_OK) {
    vehicleProfileNvsError = true;
    P4CAN_SERIAL_PRINTF("NVS: Init failed %d (%s) -> SAFE RECOVERY MODE, no CAN/BLE\n",
                  (int)err, esp_err_to_name(err));
  } else {
    bool keepBleResetGuardActive = false;
    const bool keepBleResetGuardReadOk =
        resetNvsKeepBleGuardRead(keepBleResetGuardActive);
    const NvsKeepBleGuardBootActionPure keepBleBootAction =
        nvsKeepBleGuardBootActionPure(
            keepBleResetGuardReadOk, keepBleResetGuardActive);
    if (keepBleBootAction == NVS_KEEP_BLE_GUARD_SAFE_ERROR_PURE) {
      vehicleProfileNvsError = true;
      P4CAN_SERIAL_PRINTLN("BLE-preserving reset guard unreadable -> SAFE RECOVERY MODE");
    } else if (keepBleBootAction == NVS_KEEP_BLE_GUARD_RECOVER_PURE) {
      if (!resetNvsKeepBleRecoverIfNeeded()) {
        vehicleProfileNvsError = true;
        P4CAN_SERIAL_PRINTLN("BLE-preserving reset recovery failed -> SAFE RECOVERY MODE");
      } else {
        P4CAN_SERIAL_PRINTLN("BLE-preserving reset recovered after interrupted reset");
      }
    }
    if (!vehicleProfileNvsError) {
      (void)vehicleProfileEnsureFixedModelY2024();
    }
  }

  (void)p4CanGpioLoadAtBoot();

  canTxBarrierMutex = xSemaphoreCreateMutex();
  if (!canTxBarrierMutex) {
    P4CAN_SERIAL_PRINTLN("CAN TX recovery barrier allocation failed! Rebooting...");
    restartP4CanSafely();
  }

  if (vehicleProfileNvsError) {
    wifiApBootStart();
    BaseType_t retWeb = xTaskCreatePinnedToCore(webTask, "web", 8192, nullptr, 1, &webTaskHandle, 0);
    if (retWeb != pdPASS) restartP4CanSafely();
    P4CAN_SERIAL_PRINTLN("BOOT SAFE RECOVERY MODE (NVS ERROR)");
    return;
  }

  P4CAN_SERIAL_PRINTF("Vehicle Profile=%s CAN A=%s CAN B=%s Turn=%s\n",
                vehicleProfileName(activeVehicleProfile),
                activeProfileCanAName(),
                activeProfileCanBName(),
                turnSignalVariantName(activeTurnSignalVariant));

  // Load configs for 2024 Model Y HW4.0 FSD.
  nvsSchemaRead();
  featureCfgLoad();
  gearShiftConfigLoad();
  lightingSettingsLoad();
  mppSpeedLimitLoad();
  seatMemoryLoad();
  nagCfgLoad();
  retiredLabSpeedSettingsCleanup();
  visionControlCfgLoad();
  r79CfgLoad();
  s3xyAutoLoadConfig();
  nvsSchemaFinalize();
  canBusOffPersistenceLoad();
  preheatMenuLoad();
  if (labMenuEnabled) {
    researchCaptureInit();
    driverMonitorCaptureInit();
  } else {
    P4CAN_SERIAL_PRINTLN("CAN Research Capture: LAB OFF · resources not allocated");
    P4CAN_SERIAL_PRINTLN("Driver Monitoring Capture: LAB OFF · resources not allocated");
  }

  P4CAN_SERIAL_PRINTF("Nag mode=%u id=0x%03X torqueCount=%u enabled=%u\n",
    nagCfg.mode, nagCfg.targetId, nagCfg.torqueCount, nagCfg.enabled);
  P4CAN_SERIAL_PRINTLN("Summon Monitor=ALWAYS_ON (state/capture/priority + range unlock)");
  P4CAN_SERIAL_PRINTF("R79 HW4.0 mode=1 bit19=0 bit47=1 bit18Mode=%u mode1WaitMode=%u mode1DelayMs=%u\n",
                (unsigned)r79Bit18Policy,
                (unsigned)r79Mode1TxWaitMode, (unsigned)r79Mode1DelayMs);
  P4CAN_SERIAL_PRINTF("S3XY bluetooth=%s auto-connect=%s registry=%u/%u\n",
                s3xyBluetoothEnabled ? "ON" : "OFF",
                s3xyAutoEnabled ? "true" : "false",
                (unsigned)s3xyRegisteredCount(), (unsigned)S3XY_MAX_DEVICES);

  if (!p4CanGpioValid) {
    Serial.printf("[P4-CAN] %s; WiFi/dashboard recovery only\n", p4CanGpioLastError);
    wifiApBootStart();
    const BaseType_t retWeb = xTaskCreatePinnedToCore(webTask, "web", 8192, nullptr, 1, &webTaskHandle, 0);
    if (retWeb != pdPASS) restartP4CanSafely();
    return;
  }
  P4CAN_SERIAL_PRINTLN("Driver-wake power detected. Starting CAN init immediately...");

  bool allCanReady = true;
  for (uint8_t bus = 0; bus < P4_CAN_COUNT; ++bus) {
    const bool ready = p4CanInstall(bus, canUsbPassive(),
        bus == p4CanBusB() ? TWAI_TX_QUEUE_LEN : 32);
    allCanReady = ready && allCanReady;
    Serial.printf("[P4-CAN] CAN%u %s TWAI%u TX%d RX%d %s: %s\n", bus + 1,
        p4CanRoleName(bus), bus, p4CanTxPins[bus], p4CanRxPins[bus],
        p4CanPassive[bus] ? "LISTEN_ONLY" : "NORMAL", esp_err_to_name(p4CanInitError[bus]));
  }
  nativeAReady = p4CanOnline[p4CanBusA()];
  twaiReady = p4CanOnline[p4CanBusB()];
  if (!allCanReady)
    restartP4CanSafely();
  canTwaiResetErrorAlertWindow();
  canInitTime = millis();
  bootCaptureMarkOnce(&bootCapCanInitDoneMs);
  if (!recoveryStartCanTasks()) restartP4CanSafely();
  if(xTaskCreatePinnedToCore(gearShiftTask,"autoShift",12288,nullptr,2,nullptr,0)!=pdPASS)restartP4CanSafely();
  if(xTaskCreatePinnedToCore(lightingTask,"lighting",6144,nullptr,1,nullptr,0)!=pdPASS)restartP4CanSafely();
  if(xTaskCreatePinnedToCore(seatMemoryTask,"seatMem",4096,nullptr,1,nullptr,0)!=pdPASS)restartP4CanSafely();
  bootCaptureMarkOnce(&bootCapCanTasksStartedMs);

  BaseType_t retSup = xTaskCreatePinnedToCore(canSupervisorTask, "canSup", 6144, nullptr, 3, &canSupervisorHandle, 0);
  if (retSup != pdPASS) {
    P4CAN_SERIAL_PRINTF("CAN supervisor task creation failed: %d\n", retSup);
    restartP4CanSafely();
  }

  P4CAN_SERIAL_PRINTF("[BOOT] CAN RX tasks started at %lu ms\n", (unsigned long)(millis() - bootTime));

  wifiApBootStart();
  BaseType_t retWeb = xTaskCreatePinnedToCore(webTask, "web", 8192, nullptr, 1, &webTaskHandle, 0);
  if (retWeb != pdPASS) {
    P4CAN_SERIAL_PRINTF("Web task creation failed: %d\n", retWeb);
    restartP4CanSafely();
  }

  if (s3xyBluetoothEnabled) {
    BaseType_t retS3xy = xTaskCreatePinnedToCore(s3xyMapperTask, "s3xyMap", 8192, nullptr, 1, &s3xyTaskHandle, 0);
    if (retS3xy != pdPASS) {
      P4CAN_SERIAL_PRINTF("S3XY mapper task creation failed: %d\n", retS3xy);
    }
  } else {
    s3xyTaskHandle = nullptr;
    P4CAN_SERIAL_PRINTLN("S3XY: OFF · BLE task not started");
  }

  P4CAN_SERIAL_PRINTLN("BOOT OK");
  canUsbStartTask();
  __atomic_fetch_add(&canUsbControllerEpoch, 1U, __ATOMIC_RELAXED);
}

void loop() {
#if P4CAN_SERIAL_DIAGNOSTICS
  static unsigned long lastBeatLog = 0;
  static uint32_t loopBeat = 0;
  loopBeat++;
  const unsigned long now = millis();

  if (now - lastBeatLog >= 5000) {
    lastBeatLog = now;
    const unsigned long canAgeMs = (lastCanFrameMs == 0) ? 999999 : (now - lastCanFrameMs);
    Serial.printf(
      "[BEAT] uptime=%lu loop=%lu canBeat=%lu canRxTotal=%lu webBeat=%lu canFrames=%lu canAgeMs=%lu nativeATxOk=%lu nativeATxFail=%lu sumTxOk=%lu sumTxFail=%lu heap=%u\n",
      now / 1000,
      (unsigned long)loopBeat,
      (unsigned long)canBeat,
      (unsigned long)canRxTotal(),
      (unsigned long)webBeat,
      (unsigned long)canRxTotal(),
      canAgeMs,
      (unsigned long)nativeATxOk,
      (unsigned long)nativeATxFail,
      (unsigned long)sumTxOk,
      (unsigned long)sumTxFail,
      ESP.getFreeHeap()
    );
  }
#endif
  p4UpLoop();
  vTaskDelay(pdMS_TO_TICKS(1000));
}

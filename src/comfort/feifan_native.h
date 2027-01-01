#pragma once

// 更多功能 → P4 原生设置 映射层（2024 Model Y HW4.0 FSD 精简版）
// 已移除破解 EAP 项（d1b 打灯变道 0x293、a3a EAP 自动转向灯、a3d/a3e 召唤心跳覆写）。

enum FfNative : uint8_t {
  FF_NATIVE_NONE = 0,
  FF_NATIVE_NAG,         // d1a / a1d  Nag Killer（方向盘提醒抑制同源）
  FF_NATIVE_ISA,         // a1b  ISA 提示音抑制
  FF_NATIVE_PEDAL,       // d1c  加速模式（会话级，不写 NVS）
  FF_NATIVE_DMS,         // a1a  注视提醒抑制 / 驾驶员监测
  FF_NATIVE_VISION       // a1c  禁用视觉限速
};

static const char *FEIFAN_NATIVE_IDS[] = {
    "d1a", "a1b", "d1c", "a1a", "a1c", "a1d"};
static const uint8_t FEIFAN_NATIVE_COUNT = 6;

static uint8_t feifanNativeFor(const String &id) {
  if (id == "d1a" || id == "a1d") return FF_NATIVE_NAG;
  if (id == "a1b") return FF_NATIVE_ISA;
  if (id == "d1c") return FF_NATIVE_PEDAL;
  if (id == "a1a") return FF_NATIVE_DMS;
  if (id == "a1c") return FF_NATIVE_VISION;
  return FF_NATIVE_NONE;
}

static bool ffNagApply(bool on) {
  NagConfig nc;
  portENTER_CRITICAL(&nagCfgMux);
  nc = nagCfg;
  portEXIT_CRITICAL(&nagCfgMux);
  nc.enabled = on;
  if (!nagCfgSaveCandidate(nc)) return false;
  nagCfgCommit(nc);
  return true;
}

static bool ffIsaApply(bool on) { return isaSuppressionControlApply(on); }

static bool ffPedalApply(const String &value) {
  uint8_t raw = PEDAL_MAP_RAW_STOCK;
  if (value == "comfort" || value == "chill") raw = PEDAL_MAP_RAW_CHILL;
  else if (value == "sport") raw = PEDAL_MAP_RAW_SPORT;
  else if (value == "standard" || value == "stock") raw = PEDAL_MAP_RAW_STOCK;
  else return false;
  return requestPedalMapMode(raw, "Feifan UI");
}

static bool feifanNativeApply(uint8_t kind, const String &value,
                              const char *&note, const char *&gateErr) {
  note = "native-apply-failed";
  gateErr = nullptr;
  const bool on = (value == "1" || value == "true");

  switch (kind) {
    case FF_NATIVE_NAG:
      if (!ffNagApply(on)) { note = "nag-save-failed"; return false; }
      note = "nag-enabled-updated";
      return true;

    case FF_NATIVE_ISA:
      if (!ffIsaApply(on)) { note = "isa-apply-failed"; return false; }
      note = "isa-updated";
      return true;

    case FF_NATIVE_PEDAL:
      if (!ffPedalApply(value)) { note = "pedal-rejected"; return false; }
      note = "pedal-session-set";
      return true;

    case FF_NATIVE_DMS:
      if (!driverMonitoringControlApply(on)) { note = "dms-apply-failed"; return false; }
      note = "dms-updated";
      return true;

    case FF_NATIVE_VISION:
      if (!visionControlApplySelection(on)) { note = "vision-apply-failed"; return false; }
      note = "vision-updated";
      return true;

    default:
      return false;
  }
}

static void ffNativePut(String &j, bool &first, const char *id, long v) {
  if (!first) j += ',';
  first = false;
  j += '"'; j += id; j += "\":\""; j += v; j += '"';
}

static String feifanNativeConfigJson() {
  String j = "{";
  bool first = true;

  bool nag = false;
  portENTER_CRITICAL(&nagCfgMux);
  nag = nagCfg.enabled;
  portEXIT_CRITICAL(&nagCfgMux);
  ffNativePut(j, first, "d1a", nag ? 1 : 0);
  ffNativePut(j, first, "a1d", nag ? 1 : 0);
  ffNativePut(j, first, "a1b", isaSuppressionControlSnapshot() ? 1 : 0);
  ffNativePut(j, first, "a1a", driverMonitoringControlSnapshot() ? 1 : 0);
  ffNativePut(j, first, "a1c", visionControlRequestDisabled() ? 1 : 0);

  j += '}';
  return j;
}

static String feifanNativeAppliedJson() {
  String j = "[";
  for (uint8_t i = 0; i < FEIFAN_NATIVE_COUNT; i++) {
    if (i) j += ',';
    j += '"'; j += FEIFAN_NATIVE_IDS[i]; j += '"';
  }
  j += ']';
  return j;
}

// ─────────────────────────────────────────────────────────────
// 车身门盖状态、转向角与 CAN 胎压只读解析 (Model3CAN.dbc)
//   - 0x102 ID102VCLEFT_doorStatus  : 主驾门/左后门/后视镜折叠 (P4_BODY)
//   - 0x103 ID103VCRIGHT_doorStatus : 副驾门/右后门/后备箱 (P4_BODY)
//   - 0x2E1 ID2E1VCFRONT_status     : 前备箱锁扣状态 Mux0 (P4_BODY / CHASSIS)
//   - 0x25D ID25DCP_status          : 充电口盖 (仅 P4_BODY，避免与 PARTY 0x25D 混淆)
//   - 0x3F5 ID3F5VCFRONT_lighting   : 前照灯/前后雾灯/双闪指示只读状态 (P4_BODY)
//   - 0x129 ID129SteeringAngle      : 方向盘转角 (0.1° 有符号) (CHASSIS / PARTY)
//
// 安全边界：本模块严格只读，不发任何 CAN 帧。
// ─────────────────────────────────────────────────────────────
#pragma once
#include <stdint.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"

struct FeifanBodySnapshot {
  bool valid102, valid103, valid2E1, valid25D, valid3F5, valid129;
  uint32_t last102Ms, last103Ms, last2E1Ms, last25DMs, last3F5Ms, last129Ms;
  bool flOpen, frOpen, rlOpen, rrOpen;
  bool frunkOpen, trunkOpen, chargePortOpen;
  bool mirrorsFolded;
  uint8_t mirrorFoldRaw;
  bool lowBeamOn, highBeamOn, frontFogOn, hazardOn;
  bool turnLeftOn, turnRightOn;
  int16_t steeringDeciDeg; // 0.1 deg, +left or +right per car calibration (magnitude used for cornering)
};

static portMUX_TYPE ffBodyMux = portMUX_INITIALIZER_UNLOCKED;
static FeifanBodySnapshot ffBodyState = {};

static inline bool ffLatchIsOpen(uint8_t latch) {
  // DBC: 1=OPENED, 3=CLOSING, 4=OPENING, 5=AJAR; 2=CLOSED, 0=SNA, 7=DEFAULT, 8=FAULT
  return latch == 1u || latch == 3u || latch == 4u || latch == 5u;
}

static inline void feifanBodyObserve(uint8_t bus, uint16_t id, uint8_t dlc,
                                     const uint8_t *data, uint32_t nowMs) {
  if (!data || dlc > 8u || id > 0x7FFu) return;
  const uint32_t stamp = nowMs ? nowMs : 1u;

  if (bus == P4_BODY) {
    if (id == 0x102u && dlc >= 7u) {
      const uint8_t fl = data[0] & 0x0Fu;
      const uint8_t rl = (data[0] >> 4) & 0x0Fu;
      const uint8_t fold = (data[6] >> 4) & 0x07u;
      portENTER_CRITICAL(&ffBodyMux);
      ffBodyState.valid102 = true;
      ffBodyState.last102Ms = stamp;
      ffBodyState.flOpen = ffLatchIsOpen(fl);
      ffBodyState.rlOpen = ffLatchIsOpen(rl);
      ffBodyState.mirrorFoldRaw = fold;
      ffBodyState.mirrorsFolded = (fold == 1u);
      portEXIT_CRITICAL(&ffBodyMux);
      return;
    }
    if (id == 0x103u && dlc >= 8u) {
      const uint8_t fr = data[0] & 0x0Fu;
      const uint8_t rr = (data[0] >> 4) & 0x0Fu;
      const uint8_t tr = data[7] & 0x0Fu;
      portENTER_CRITICAL(&ffBodyMux);
      ffBodyState.valid103 = true;
      ffBodyState.last103Ms = stamp;
      ffBodyState.frOpen = ffLatchIsOpen(fr);
      ffBodyState.rrOpen = ffLatchIsOpen(rr);
      ffBodyState.trunkOpen = ffLatchIsOpen(tr);
      portEXIT_CRITICAL(&ffBodyMux);
      return;
    }
    if (id == 0x25Du && dlc >= 2u) {
      const bool chgOpen = (data[1] & 0x04u) != 0u;
      portENTER_CRITICAL(&ffBodyMux);
      ffBodyState.valid25D = true;
      ffBodyState.last25DMs = stamp;
      ffBodyState.chargePortOpen = chgOpen;
      portEXIT_CRITICAL(&ffBodyMux);
      return;
    }
    if (id == 0x3F5u && dlc >= 6u) {
      const uint8_t indL = data[0] & 0x03u;
      const uint8_t indR = (data[0] >> 2) & 0x03u;
      const bool haz = ((data[0] >> 4) & 0x0Fu) != 0u;
      const bool lowOn = ((data[3] >> 6) & 0x03u) == 1u;
      const bool hiOn = (data[4] & 0x30u) != 0u;
      // 注意：实车静止关灯时 data[5] 稳态常为 0x04（bit2=1），避免将 ((data[5]>>2)&3)==1 误判为前雾灯开启
      const bool fogOn = (data[5] & 0x03u) == 1u;
      portENTER_CRITICAL(&ffBodyMux);
      ffBodyState.valid3F5 = true;
      ffBodyState.last3F5Ms = stamp;
      ffBodyState.turnLeftOn = (indL != 0u);
      ffBodyState.turnRightOn = (indR != 0u);
      ffBodyState.hazardOn = haz;
      ffBodyState.lowBeamOn = lowOn;
      ffBodyState.highBeamOn = hiOn;
      ffBodyState.frontFogOn = fogOn;
      portEXIT_CRITICAL(&ffBodyMux);
      return;
    }
  }

  if (id == 0x2E1u && dlc >= 2u && (data[0] & 0x07u) == 0u) {
    const uint8_t frk = (data[0] >> 3) & 0x0Fu;
    portENTER_CRITICAL(&ffBodyMux);
    ffBodyState.valid2E1 = true;
    ffBodyState.last2E1Ms = stamp;
    ffBodyState.frunkOpen = ffLatchIsOpen(frk);
    portEXIT_CRITICAL(&ffBodyMux);
    return;
  }

  if (bus != P4_BODY && id == 0x129u && dlc >= 5u) {
    const uint32_t raw14 = ((uint32_t)data[2]) | (((uint32_t)(data[3] & 0x3Fu)) << 8);
    if (raw14 != 0x3FFFu) {
      const int16_t deciDeg = (int16_t)((int32_t)raw14 - 8192);
      portENTER_CRITICAL(&ffBodyMux);
      ffBodyState.valid129 = true;
      ffBodyState.last129Ms = stamp;
      ffBodyState.steeringDeciDeg = deciDeg;
      portEXIT_CRITICAL(&ffBodyMux);
    }
    return;
  }
}

static inline FeifanBodySnapshot feifanBodySnapshot() {
  portENTER_CRITICAL(&ffBodyMux);
  const FeifanBodySnapshot snap = ffBodyState;
  portEXIT_CRITICAL(&ffBodyMux);
  return snap;
}

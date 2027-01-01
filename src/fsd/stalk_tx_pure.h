#pragma once
#include <stdint.h>
#include <string.h>

// Minimal 0x249 SCCM_leftStalk checksum and direct S3XY button turn-signal TX helpers
// for 2024 Model Y (physical turn stalk on BODY CAN A).
// All NOA Auto Blinker / Advanced EAP logic has been removed.

static inline uint8_t leftStalkChecksumPure(const uint8_t frame[4], uint8_t counter) {
  uint16_t sum = 0x49u + 0x02u;
  sum += (uint16_t)((frame[1] & 0xF0u) | (counter & 0x0Fu));
  sum += frame[2];
  sum += frame[3];
  return (uint8_t)(sum & 0xFFu);
}

static inline bool stalkFramePreparePure(const uint8_t *stock, uint8_t dlc,
                                         uint8_t counter, uint8_t turn,
                                         uint8_t out[4]) {
  if (!stock || dlc < 4u || !out) return false;
  memcpy(out, stock, 4u);
  out[1] = (uint8_t)((out[1] & 0xF0u) | (counter & 0x0Fu));
  out[2] = (uint8_t)((out[2] & 0xF0u) | (turn & 0x0Fu));
  out[0] = leftStalkChecksumPure(out, counter);
  return true;
}

enum BlinkerTxSourcePure : uint8_t {
  BLINKER_TX_SOURCE_NONE_PURE = 0,
  BLINKER_TX_SOURCE_S3XY_PURE = 2,
  BLINKER_TX_SOURCE_S3XY_AP_PURE = 3
};

struct BlinkerTxRequestStatePure {
  uint8_t pendingDir;
  uint8_t pendingSource;
  uint32_t requestedMs;
};

#define STALK_UP_2 4
#define STALK_DOWN_2 8
static inline uint8_t blinkerApTurnPure(uint8_t dir) {
  return dir == 1 ? STALK_DOWN_2 : dir == 2 ? STALK_UP_2 : 0;
}
static inline bool blinkerDirectSourcePure(uint8_t source) {
  return source == BLINKER_TX_SOURCE_S3XY_PURE || source == BLINKER_TX_SOURCE_S3XY_AP_PURE;
}

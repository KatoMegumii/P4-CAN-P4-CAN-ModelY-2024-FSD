#pragma once
// ═══════════════════════════════════════════════════════════════════════════
// Wi-Fi 实时抓包与在线 CAN ID 差值监控（/api/capture/*）
// ═══════════════════════════════════════════════════════════════════════════
//
// 专为 Wi-Fi 远程调试与 AI/PC 逆向开发设计：
//   1. 大容量 PSRAM 环形帧缓冲（131,072 帧 = 2 MB ≈ 全三路 30-45 秒，过滤后可达数小时）
//   2. 支持单 ID 或最多 16 个 ID 白名单 + 按物理总线（BODY / CHASSIS / PARTY）过滤
//   3. 支持游标增量拉取（GET /api/capture/frames?since=<seq>），PC 可通过 Wi-Fi 实时流式抓取
//   4. 独立「在线 CAN ID 状态表 + 变化差值（Diff）」引擎（/api/capture/table & /api/capture/mark）：
//      - 懒分配在 PSRAM（约 80 KB），关闭时仅 1 次 volatile bool 判断，零额外开销
//      - 标记基线后操作车辆按键/开关，立刻定位哪些 (总线, ID) 及具体字节/位发生变化
//   5. 100% 只读，绝不向任何总线发帧；支持 Master Kill / 被动模式同步观测
// ═══════════════════════════════════════════════════════════════════════════

#include <esp_heap_caps.h>

#define FF_CAP_LIMIT_PSRAM 131072u
#define FF_CAP_LIMIT_RAM 2048u
#define FF_CAP_MAX_IDS 16u

#define FF_TABLE_SLOTS 2048u  // 必须为 2 的幂次；负载 <20%，O(1) 探测
#define FF_TABLE_EMPTY_KEY 0xFFFFu

struct FfCapEntry {
  uint32_t ms;
  uint16_t id;
  uint8_t bus;
  uint8_t dlc;
  uint8_t d[8];
};

struct FfTableEntry {
  uint16_t key;        // FF_TABLE_EMPTY_KEY 表示空槽；否则 (bus << 12) | (id & 0x7FF)
  uint16_t id;
  uint8_t bus;
  uint8_t dlc;
  uint8_t changedMask; // bit0..bit7 对应自基线（或上次）以来发生变化的字节
  uint8_t markValid;   // 1 表示已记录 markData 基线
  uint32_t count;      // 累计接收帧数
  uint32_t changeCount;// 相对上一帧载荷发生变化的次数
  uint32_t firstMs;
  uint32_t lastMs;
  uint8_t data[8];
  uint8_t markData[8];
};

static FfCapEntry *ffCapBuf = nullptr;
static uint32_t ffCapCap = 0;
static volatile bool ffCapOn = false;
static volatile uint32_t ffCapHead = 0;
static volatile uint32_t ffCapTotal = 0;
static volatile uint32_t ffCapSeq = 0;
static volatile uint8_t ffCapBusMask = 0x07;  // bit0=BODY bit1=CHASSIS bit2=PARTY
static volatile uint16_t ffCapId = 0;         // 向后兼容：单 ID 或首 ID
static uint16_t ffCapIds[FF_CAP_MAX_IDS] = {};
static volatile uint8_t ffCapIdCount = 0;
static volatile bool ffCapPsram = false;
static volatile uint32_t ffCapStartMs = 0;
static portMUX_TYPE ffCapMux = portMUX_INITIALIZER_UNLOCKED;

static FfTableEntry *ffTableBuf = nullptr;
static volatile bool ffTableOn = false;
static volatile bool ffTablePsram = false;
static volatile bool ffTableMarked = false;
static volatile uint32_t ffTableMarkMs = 0;
static volatile uint32_t ffTableEntries = 0;
static portMUX_TYPE ffTableMux = portMUX_INITIALIZER_UNLOCKED;

static bool ffCapAlloc() {
  if (ffCapBuf) return true;
  const size_t bytes = sizeof(FfCapEntry) * FF_CAP_LIMIT_PSRAM;
  void *p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p) {
    ffCapBuf = (FfCapEntry *)p;
    ffCapCap = FF_CAP_LIMIT_PSRAM;
    ffCapPsram = true;
    return true;
  }
  p = heap_caps_malloc(sizeof(FfCapEntry) * FF_CAP_LIMIT_RAM, MALLOC_CAP_8BIT);
  if (!p) return false;
  ffCapBuf = (FfCapEntry *)p;
  ffCapCap = FF_CAP_LIMIT_RAM;
  ffCapPsram = false;
  return true;
}

static bool ffTableAlloc() {
  if (ffTableBuf) return true;
  const size_t bytes = sizeof(FfTableEntry) * FF_TABLE_SLOTS;
  void *p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p) {
    ffTablePsram = true;
  } else {
    p = heap_caps_malloc(bytes, MALLOC_CAP_8BIT);
    ffTablePsram = false;
  }
  if (!p) return false;
  FfTableEntry *tbl = (FfTableEntry *)p;
  for (uint32_t i = 0; i < FF_TABLE_SLOTS; ++i) {
    tbl[i].key = FF_TABLE_EMPTY_KEY;
  }
  ffTableBuf = tbl;
  ffTableEntries = 0;
  ffTableMarked = false;
  ffTableMarkMs = 0;
  return true;
}

static void ffTableClear() {
  if (!ffTableBuf) return;
  portENTER_CRITICAL(&ffTableMux);
  for (uint32_t i = 0; i < FF_TABLE_SLOTS; ++i) {
    ffTableBuf[i].key = FF_TABLE_EMPTY_KEY;
  }
  ffTableEntries = 0;
  ffTableMarked = false;
  ffTableMarkMs = 0;
  portEXIT_CRITICAL(&ffTableMux);
}

static bool ffTableStart(bool clearExisting = false) {
  if (!ffTableAlloc()) return false;
  if (clearExisting) ffTableClear();
  ffTableOn = true;
  return true;
}

static void ffTableStop() { ffTableOn = false; }

static bool ffTableMark() {
  if (!ffTableBuf) {
    if (!ffTableStart(false)) return false;
  }
  const uint32_t now = (uint32_t)millis();
  portENTER_CRITICAL(&ffTableMux);
  for (uint32_t i = 0; i < FF_TABLE_SLOTS; ++i) {
    FfTableEntry &e = ffTableBuf[i];
    if (e.key == FF_TABLE_EMPTY_KEY) continue;
    for (uint8_t k = 0; k < 8u; ++k) e.markData[k] = e.data[k];
    e.markValid = 1u;
    e.changedMask = 0u;
    e.changeCount = 0u;
  }
  ffTableMarked = true;
  ffTableMarkMs = now;
  portEXIT_CRITICAL(&ffTableMux);
  return true;
}

static inline bool ffCapMatchId(uint16_t id) {
  const uint8_t cnt = ffCapIdCount;
  if (cnt == 0u) return true;
  for (uint8_t i = 0; i < cnt; ++i) {
    if (ffCapIds[i] == id) return true;
  }
  return false;
}

static inline void ffTableObserveLocked(uint8_t bus, uint16_t id, uint8_t dlc,
                                        const uint8_t *d, uint32_t nowMs) {
  const uint16_t key = (uint16_t)(((uint16_t)(bus & 0x03u) << 12) | (id & 0x7FFu));
  uint32_t idx = ((((uint32_t)bus + 1u) * 2654435761u) ^ ((uint32_t)id * 40503u)) &
                 (FF_TABLE_SLOTS - 1u);
  for (uint32_t probe = 0; probe < FF_TABLE_SLOTS; ++probe) {
    FfTableEntry &e = ffTableBuf[idx];
    if (e.key == key) {
      uint8_t prevDiff = 0u;
      for (uint8_t k = 0; k < 8u; ++k) {
        const uint8_t nv = (k < dlc) ? d[k] : 0u;
        if (nv != e.data[k]) prevDiff |= (uint8_t)(1u << k);
        e.data[k] = nv;
      }
      if (e.markValid) {
        uint8_t markDiff = 0u;
        for (uint8_t k = 0; k < 8u; ++k) {
          if (e.data[k] != e.markData[k]) markDiff |= (uint8_t)(1u << k);
        }
        e.changedMask |= markDiff;
      } else {
        e.changedMask |= prevDiff;
      }
      if (prevDiff != 0u) e.changeCount = (uint32_t)(e.changeCount + 1u);
      e.dlc = dlc;
      e.count = (uint32_t)(e.count + 1u);
      e.lastMs = nowMs;
      return;
    }
    if (e.key == FF_TABLE_EMPTY_KEY) {
      e.key = key;
      e.id = id;
      e.bus = bus;
      e.dlc = dlc;
      e.changedMask = ffTableMarked ? 0xFFu : 0u;  // 标记后新出现的 ID 视作变化
      e.markValid = 0u;
      e.count = 1u;
      e.changeCount = ffTableMarked ? 1u : 0u;
      e.firstMs = nowMs;
      e.lastMs = nowMs;
      for (uint8_t k = 0; k < 8u; ++k) {
        e.data[k] = (k < dlc) ? d[k] : 0u;
        e.markData[k] = 0u;
      }
      ffTableEntries = (uint32_t)(ffTableEntries + 1u);
      return;
    }
    idx = (idx + 1u) & (FF_TABLE_SLOTS - 1u);
  }
}

// 热路径：三路 CAN 每收到一帧调用一次。未开启任何抓包/状态表时仅 2 次 bool 读即返回。
static inline void ffCapObserve(uint8_t bus, uint16_t id, uint8_t dlc, const uint8_t *d) {
  const bool doCap = ffCapOn && (ffCapBuf != nullptr);
  const bool doTable = ffTableOn && (ffTableBuf != nullptr);
  if ((!doCap && !doTable) || bus > 2u || !d || dlc > 8u) return;
  const uint32_t nowMs = (uint32_t)millis();

  if (doTable) {
    portENTER_CRITICAL(&ffTableMux);
    ffTableObserveLocked(bus, id, dlc, d, nowMs);
    portEXIT_CRITICAL(&ffTableMux);
  }

  if (doCap) {
    if (!(ffCapBusMask & (1u << bus))) return;
    if (!ffCapMatchId(id)) return;
    portENTER_CRITICAL(&ffCapMux);
    const uint32_t slot = ffCapHead;
    FfCapEntry &e = ffCapBuf[slot];
    e.ms = nowMs;
    e.id = id;
    e.bus = bus;
    e.dlc = dlc;
    for (uint8_t i = 0; i < dlc; i++) e.d[i] = d[i];
    for (uint8_t i = dlc; i < 8; i++) e.d[i] = 0;
    ffCapHead = (slot + 1u) % ffCapCap;
    ffCapTotal = (uint32_t)(ffCapTotal + 1u);
    ffCapSeq = (uint32_t)(ffCapSeq + 1u);
    portEXIT_CRITICAL(&ffCapMux);
  }
}

static bool ffCapStartMulti(uint8_t busMask, const uint16_t *ids, uint8_t idCount) {
  if (!ffCapAlloc()) return false;
  ffCapOn = false;
  uint8_t cleanMask = (uint8_t)(busMask & 0x07u);
  if (!cleanMask) cleanMask = 0x07u;
  if (idCount > FF_CAP_MAX_IDS) idCount = FF_CAP_MAX_IDS;
  portENTER_CRITICAL(&ffCapMux);
  ffCapBusMask = cleanMask;
  ffCapIdCount = idCount;
  for (uint8_t i = 0; i < idCount; ++i) ffCapIds[i] = ids[i];
  ffCapId = (idCount > 0u) ? ids[0] : 0u;
  ffCapTotal = 0;
  ffCapHead = 0;
  portEXIT_CRITICAL(&ffCapMux);
  ffCapStartMs = (uint32_t)millis();
  ffCapOn = true;
  return true;
}

static bool ffCapStart(uint8_t busMask, uint16_t idFilter) {
  if (idFilter != 0u) {
    uint16_t one[1] = {idFilter};
    return ffCapStartMulti(busMask, one, 1u);
  }
  return ffCapStartMulti(busMask, nullptr, 0u);
}

static void ffCapStop() { ffCapOn = false; }

static void ffCapClear() {
  portENTER_CRITICAL(&ffCapMux);
  ffCapTotal = 0;
  ffCapHead = 0;
  portEXIT_CRITICAL(&ffCapMux);
}

static uint32_t ffCapFirstSeq() {
  const uint32_t total = ffCapTotal;
  return (total > ffCapCap) ? (total - ffCapCap) : 0u;
}

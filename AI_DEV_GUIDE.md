# P4-CAN · 2024 Model Y HW4.0 FSD 开发与 AI 协作编译指南 (`AI_DEV_GUIDE.md`)

> **文档定位**：本文档专门面向 **AI 编程助手（Cursor / Claude Code / Antigravity / Codex / Gemini 等）** 与二次开发者。在修改任何代码、编译固件或执行 OTA 前，**必须先完整阅读第 1～4 节**，严格遵守防变砖编译规范与实车 CAN 协议约束。

---

## 1. 给 AI 与开发者的强制编译防变砖铁律（CRITICAL）

> **⚠️ 违反以下任意一条都会导致 `WT9932P4C61-TINY` 无限重启、Wi-Fi 失联或 OTA 变砖！**

### 1.1 目标板卡与工具链基线
| 项目 | 强制规格 |
| :--- | :--- |
| **主控板** | **Wireless-Tag `WT9932P4C61-TINY`**（模块 `WT01P461-S1-N16R32X`） |
| **芯片与存储** | ESP32-P4 rev 3.2 + **ESP32-C61** 无线协处理器（4-bit SDIO，协处理器固件 `2.12.8`）、**16 MB Flash**、**32 MB PSRAM** |
| **Arduino 核心** | **`esp32:esp32` `3.3.13`**（IDF 5.5 兼容；切勿随意降级或换不兼容核心） |
| **ESP-Hosted 与板载占用引脚** | `HOSTED_CLK=18, CMD=19, D0=14, D1=15, D2=16, D3=17, RESET=13, C6_BOOT=2, ONBOARD_RGB_LED=51`，加 USB CDC `24, 25`（共 11 个禁止用作 CAN 的引脚，定义于 `pin_config.h` 与 `can_gpio_pure.h`；注意 GPIO `6` 和 `54` 在本板上**允许**使用！） |
| **三路 CAN 默认引脚** | `CAN 1 (BODY)` = `TX 4 / RX 5`<br>`CAN 2 (CHASSIS)` = `TX 6 / RX 3`<br>`CAN 3 (PARTY)` = `TX 20 / RX 21` |

### 1.2 为什么必须链接 `p4_hosted_c61_compat.c` 与 `-Wl,--wrap`？
Arduino-ESP32 `3.3.13` 预编译的 `libespressif__esp_hosted.a` 仅识别 `ESP32-C6`（chip ID `13`），当底板协处理器为 **`ESP32-C61`**（chip ID `20`）时，启动阶段的 `verify_host_config_for_slave()` 会直接触发断言崩溃循环重启。
- 本仓库根目录的 **`p4_hosted_c61_compat.c`** 实现了 `__wrap_process_priv_communication`，在运行时把来自 C61 的 `chip_id=20` 透明映射为 `13` 后再调用 `__real_process_priv_communication`。
- **编译命令必须携带链接器参数**：
  ```text
  --build-property "compiler.c.elf.extra_flags=-Wl,--wrap=process_priv_communication"
  ```
- **绝对不要删除 `p4_hosted_c61_compat.c`**，也绝对不要遗漏上述 `--build-property`！

### 1.3 标准编译命令（Arduino CLI）
主 `.ino` 文件名为 **`P4-CAN-Universal-v3.35.3.ino`**。Arduino CLI 要求所在目录名与主 `.ino` 同名，若本地克隆目录名不同（例如 `P4-CAN-ModelY-2024-FSD`），先建一个目录联接（Windows Junction / Linux symlink）：

```powershell
# Windows (PowerShell 7 / pwsh) 示例：建临时目录联接
New-Item -ItemType Junction -Path ".\P4-CAN-Universal-v3.35.3" -Target "<repo-abs-path>"

# 精确 16 MB 双 3 MB OTA 分区 FQBN（WT9932P4C61-TINY 专用！）
$fqbn = "esp32:esp32:esp32p4:ChipVariant=postv3,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=enabled,USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=qio"

arduino-cli compile `
  --fqbn $fqbn `
  --build-path ".\build_cache_wt9932p4c61" `
  --output-dir ".\build_wt9932p4c61_out" `
  --build-property "compiler.c.elf.extra_flags=-Wl,--wrap=process_priv_communication" `
  ".\P4-CAN-Universal-v3.35.3"
```

### 1.4 OTA 刷机前 4 项强制门禁检查（每次必做！）
1. **前端同步与语法检查**（只要改过 `dashboard_source.html`）：
   ```powershell
   python tools/build_dashboard.py   # -> index_html.h (gzip)
   python tools/build_demo.py        # -> dashboard_demo.html
   ```
   并用 `node --check` 逐个校验 `dashboard_source.html` 内全部 `<script>` 块零语法错误。
2. **ELF 符号校验（防 C61 崩溃铁律）**：
   ```powershell
   $nm = Get-ChildItem "$env:LOCALAPPDATA\Arduino15\packages\esp32\tools" -Recurse -Filter "riscv32-esp-elf-nm.exe" | Select-Object -First 1 -ExpandProperty FullName
   & $nm ".\build_wt9932p4c61_out\P4-CAN-Universal-v3.35.3.ino.elf" | Select-String "process_priv_communication"
   ```
   输出中**必须同时出现以下两行**，缺一不可：
   ```text
   xxxxxxxx T __wrap_process_priv_communication
   xxxxxxxx T process_priv_communication
   ```
3. **只上传 `.ino.bin`**：Wi-Fi OTA（`POST http://192.168.4.1/update`）**只能上传 `P4-CAN-Universal-v3.35.3.ino.bin`**（约 1.73 MB，占 3 MB OTA 槽 ~55%），**严禁上传 `.merged.bin`！**
4. **仅在驻车 P 挡 OTA**：执行任何 OTA 或重启前，先确认车辆静止（`vehSpeedKph == 0`），**严禁在行车途中 OTA！**

### 1.5 适配其他 ESP32-P4 开发板（如 Waveshare 32 MB + ESP32-C6）
若其他社区开发者使用 **32 MB Flash + ESP32-C6** 板卡（如微雪 ESP32-P4-WIFI6）：
1. 修改 `pin_config.h` 中的 `HOSTED_RESET` / `HOSTED_C6_BOOT` 及默认 CAN 引脚，同步调整 `can_gpio_pure.h` 中的 `P4_CAN_GPIO_IN_USE` 保留引脚数组（注意 `dashboard_source.html` 已支持动态读取固件下发的 `allowedPins`，无需改前端）。
2. 将 FQBN 中的 `FlashSize=16M,PartitionScheme=app3M_fat9M_16MB` 改为 `FlashSize=32M,PartitionScheme=app5M_fat24M_32MB`（C6 协处理器可不加 `--wrap`，加上也无害，因为 `p4_hosted_c61_compat.c` 仅对 `chip_id==20` 做重映射）。

---

## 2. 目标车辆锁定与设计红线（Design Guardrails）

| 项目 | 锁定值 / 说明 |
| :--- | :--- |
| **目标车型** | **2024 款 Tesla Model Y（老款车身 / 非焕新 Juniper）· HW4.0 · 已购 FSD** |
| **固件版本** | `v3.35.3-MY24-HW4-FSD`（定义于 `P4-CAN-Universal-v3.35.3.ino`） |
| **Profile / Topology** | 永久锁定 `VEHICLE_MODEL_Y_LEGACY` (`3`) + `VEHICLE_TOPOLOGY_TRIPLE_STANDARD` (`2`) + `TURN_SIGNAL_STALK` (`1`) |
| **启动行为** | `setup()` 首行熄灭板载 WS2812（GPIO51），随后调用 `vehicleProfileEnsureFixedModelY2024()` 自动锁定配置并直连三路 CAN（无首次车型向导） |
| **R79 策略** | HW4.0 默认固定策略（`bit47=1`、`bit18=STOCK`、Mode 1 立即回声、2 ms 等待、MUX2+150 ms 重注入）；前端已隐藏 R79 配置面板，底层 `0x3FD MUX1` 引擎保留支撑 DMS 与视觉限速 |

### 严禁踩踏的红线
1. **不重新引入其他车型代码**：Model Y L、Model Y Juniper、Model 3 Highland/Legacy、双线拓扑、无拨杆 `0x3C2`、HW3 R79。
2. **不重新引入任何 EAP 破解/欺骗功能**：TLSSC 免重启 (`0x331`) / 红绿灯 (`0x3FD MUX0`)、ULC/ALC 变道破解 (`0x3F8` / `0x293`)、NOA 自动转向灯 (`0x24A`)、连续 AP、FSD 可视化强开、国家/地图区域伪装 (`0x238` countryCode / `0x7FF`)。
3. **所有 CAN TX 必须经由 `p4CanSend*`**：确保 `p4MasterKill`（总开关）始终是全部 CAN 发送的唯一硬闸门。
4. **严禁向 `BODY` 总线注入 `0x238`**：实车测试表明向 BODY 总线注入 `0x238` 会引发 BODY `Bus-Off` 并触发三总线重置，MPP 仅允许发 `CHASSIS` 总线。
5. **严禁在未确认车机状态下往实车盲发未经验证的 CAN 帧**，调试优先使用只读抓包接口。

---

## 3. 2024 Model Y HW4.0 实车踩坑与协议验证备忘（必读！）

以下结论均来自真实 2024 款中国版 Model Y HW4.0 实车路试抓包，**极其重要，请勿推翻**：

1. **MPP 地图限速的真实载体是 `CHASSIS 0x2F8`，不是 `0x3D9`！**
   - 老版开源 DBC 把 `UI_mppSpeedLimit` 写在 `0x3D9`，但实车抓包证实 2024 HW4.0 室外行驶全程 `0x3D9` 后三字节恒为 `01 00 00`。
   - 2024 HW4.0 真正承载 `UI_mppSpeedLimit` 的帧是 **`CHASSIS 0x2F8`**（DLC 8，1 Hz，**无滚动计数、无校验和**）：
     - 实车样本（地库 30 km/h）：`00 A9 5D 34 00 E8 06 1F` → `data[6] & 0x1F = 0x06`（`6 × 5 = 30 km/h`）
     - 实车样本（道路 60 km/h）：`06 40 05 04 00 E8 0C 1F` → `data[6] & 0x1F = 0x0C`（`12 × 5 = 60 km/h`）
     - `data[5] bit6 = 1`（KPH），`data[6] bit7` = `UI_conditionalLimitActive`，`data[7] bits 4..0` = `UI_conditionalSpeedLimit`（`0x1F = SNA`）。
   - **闭环实证**：在 `CHASSIS` 上对 `0x2F8` 做 **0 ms 收帧即时跟发 + 100 ms 稳态压制**（并同步严格单帧跟发 `0x238` `cnt+1`），`CHASSIS 0x399` 的 **`DAS_fusedSpeedLimit` (`data[1] & 0x1F` × 5)** 实时从 `60` 跳变并稳定保持在 `70 km/h`！
   - **`0x238` 不可多发**：`0x238` 含 4-bit 滚动计数器（`d6[7:4]`）与累加校验和，只能收帧后严格跟发 **1 帧 `stockCounter + 1`**；若在周期内发 2 帧会导致计数 `+2` 引发原车下一帧倒退。
2. **DMS 屏蔽摄像头（`0x3FD MUX1 bit43=0`）时序特性**：
   - 2024 HW4.0 车机每秒会发送 **3 帧**原车 `0x3FD MUX1 (bit43=1)`（间隔 `+0 ms / +170 ms / +500 ms`），`+170 ms` 那帧会打断原先的 MUX2+150 ms 静默补发。
   - 解决方案：在 `vehicle_logic.h` 的 `r79FixedTick()` 中增加了 AP 期间 **150 ms 稳态补发**，且**必须维护独立的 `r79DmsKeepaliveAttemptMs` 尝试时间戳**（不能只依赖发送成功才更新的 `r79LabLastTxMs`），否则总线繁忙时会空转刷 `periodicTxFail`。
   - 注意不要在 `r79LabMux` 临界区内嵌套调用会加 `stateMux` 锁的函数（先锁外快照再进临界区）。
3. **`0x3E9` (`DAS_bodyControls`) 雨刮空闲值是 `0xF (SNA)`，不是 `0`**：
   - 实车静态样本：`F1 08 00 00 00 00 50 35`（`d0[7:4] = 15`）。判断有效雨刮请求必须用 `spd >= 1 && spd <= 14`。
4. **`dashboard_source.html` 前端闭包陷阱**：
   - `dashboard_source.html` 第 3510 行起的大段脚本包裹在 `(function(){ ... })();` IIFE 中；顶部 `pollTick()` 在独立 `<script>` 块里调用 `fetchXxx`。**凡是在闭包内新增的轮询函数，必须显式写 `window.fetchXxx = fetchXxx;`**，否则页面会报 `ReferenceError` 并永久卡在「正在读取保存的设置…」。
   - 同理，`canGpioAllowed` 必须动态采纳固件 `/api/can/gpio` 返回的 `allowedPins`，不可硬编码特定开发板引脚表。
5. **驻车休眠时部分帧停发属正常现象**：
   - P 挡深度静止时 `0x257`（车速）与 `0x118`（挡位）可能暂不广播，踩刹车/挂挡后立即恢复。

---

## 4. 代码架构与文件职责总表

### 4.1 入口、板级兼容与核心总线层
| 文件 | 职责 |
| :--- | :--- |
| `P4-CAN-Universal-v3.35.3.ino` | `FW_VERSION`、全部头文件 include 顺序、`setup()` 初始化（熄灭 GPIO51 RGB、NVS、锁定 MY24 配置、加载各模块配置、初始化 CAN / BLE / Wi-Fi / WebServer / FreeRTOS 任务） |
| `p4_hosted_c61_compat.c` | **ESP32-C61 兼容核心**：`__wrap_process_priv_communication` 拦截并把 C61 chip ID `20` 映射为 C6 `13` |
| `pin_config.h` / `can_gpio_pure.h` / `can_gpio_runtime.h` | `WT9932P4C61-TINY` 引脚定义、保留引脚白名单（含 GPIO51）、三路 CAN 默认映射（`4/5`、`6/3`、`20/21`）、NVS 持久化与自动扫描 |
| `vehicle_profile.h` | 锁定 `Model Y 2024 HW4.0`（`VEHICLE_MODEL_Y_LEGACY`、`BODY+CHASSIS+PARTY`、`STALK`） |
| `p4_can.h` / `p4_can_mode_pure.h` | 3 路 TWAI 初始化、TX 统一出口 `p4CanSend*`、`p4MasterKill` 硬闸门、`p4CanBusA()=P4_BODY`、`p4CanBusB()=P4_CHASSIS`、`p4CanBusExtra()=P4_PARTY` |
| `p4_twai_driver.c` / `p4_twai_hal_v1.c` / `p4_twai_priority.h` / `p4_twai_diag.c` | 定制 ESP32-P4 TWAI 驱动（R79 优先发送队列、0x3FD MUX1 即时发送、IDF 5.5 兼容） |
| `p4can_core_state.h` / `p4can_forward.h` | 跨模块共享状态、互斥锁与前置声明 |
| `can_core.h` / `can_runtime.h` | 三路 CAN RX 任务分发、`canSupervisorTask` 离线恢复守护、各模块 observe/service 入口 |
| `runtime_gate_pure.h` / `das_status_pure.h` / `ap_display_hold_pure.h` / `tesla_can_fields_pure.h` | AP/NOA/FSD 状态机（`dasAutopilotState4`：3/4=Autosteer、5=NOA、6=FSD）、挡位/车速/校验和纯函数 |

### 4.2 FSD / 辅助驾驶核心模块
| 文件 | 职责 |
| :--- | :--- |
| `mpp_speed_limit_pure.h` / `mpp_speed_limit_runtime.h` | **MPP 智能地图限速修改**：CHASSIS `0x2F8`（0 ms 即时跟发 + 100 ms 稳态压制）+ `0x238`（严格单帧跟发）+ `0x399` 融合限速监控；4 段智能、高架/隧道防骤降、2.5 s 防闪降滤波、巡航低速误报屏蔽、增量模式、固定模式 |
| `vehicle_logic.h` | **主业务中枢**：R79 (`0x3FD MUX1`) 实时改写与 DMS 150 ms 稳态补发、Vision Speed Control (`bit49=0`)、Summon 状态机与 `0x309→0x3DB` 距离解锁、PedalMap + AP Drive Profile (`0x334`)、S3XY `0x249` 直发 |
| `r79_fixed_policy_pure.h` / `r79_dms_composition_pure.h` | HW4 R79 策略与 DMS (`bit43`) / Vision (`bit49`) 字节合成 |
| `vision_speed_control_pure.h` / `isa_suppression_pure.h` | 视觉限速屏蔽（`0x3FD bit49=0`）与 ISA 限速提示音抑制（`0x399`） |
| `mode_h_pure.h` / `mode_h_runtime.h` / `tsl9_*` | Nag Killer Mode H 方向盘扭矩引擎（`0x370`）与 TSL9 Hands-On 降级（`0x399/0x39B`） |
| `summon_state_pure.h` / `summon_range_unlock_pure.h` | 智能召唤状态与无限距离解锁（`0x309 → 0x3DB`） |
| `pedal_map_session_pure.h` / `stalk_tx_pure.h` | 踏板响应仲裁（`0x334`）与左拨杆校验和（`0x249`） |

### 4.3 车身、热管理、灯光、座椅、自动换挡与蓝牙按键
| 文件 | 职责 |
| :--- | :--- |
| `lighting/lighting_runtime.h` / `lighting_reference_pure.h` / `lighting_web.h` | 灯光引擎（远光/雾灯/转向辅助/爆闪）+ 三项行车自动化：**AP/FSD 自动雨刮抑制**（`0x3E9`/`0x273`）、**急刹自动双闪**（`0x3E9`）、**倒车外后视镜防眩目临时关闭**（`0x2D3`） |
| `preheat_pure.h` / `preheat_runtime.h` | 电池手动预热（`0x347 / 0x082`）与全链路热管理遥测 |
| `seat_memory.h` / `seat_memory_pure.h` | 副驾座椅四轴记忆（`0x4F3`） |
| `automatic_shift/gear_shift_*.h` | SmartShift 自动换挡（`0x229` / `0x678`） |
| `feifan_battery.h` / `feifan_body_state.h` / `feifan_super3can.h` / `feifan_native.h` / `feifan_service.h` | 首页 BMS/车体遥测与底盘扩展（越野/漂移/狂暴/低速滚轮换挡） |
| `service_settings.h` / `s3xy_ble.h` / `p4_ble_*.h` | 服务模式单次进入（`0x339`）与 S3XY 蓝牙物理按键 |

### 4.4 抓包、诊断、网络与 Web 面板
| 文件 | 职责 |
| :--- | :--- |
| `feifan_capture.h` / `tools/p4_wifi_probe.py` | 2 MB PSRAM 环形抓包（131,072 帧、16 ID 过滤、三路总线挂载）、2048 槽实时 CAN ID 字节变化 Diff 表、CSV 导出（`/api/capture/export.csv`）与零依赖 PC CLI |
| `can_research_capture*.h` / `r79_timing_*.h` / `driver_monitor_capture*.h` / `can_error_*.h` / `can_busoff_persistence*.h` | 多段只读研究抓包、R79 时序取证、DMS 抓包与 CAN 错误/Bus-Off 持久化 |
| `p4_network.h` / `p4_uplink.h` / `web_api.h` / `feifan_api.h` | SoftAP（默认密码 `12345678`，NVS `wifiap` 持久化自定义密码）+ STA 中继 + 全部 HTTP REST API & OTA `/update` |
| `dashboard_source.html` / `index_html.h` / `dashboard_demo.html` / `tools/build_dashboard.py` / `tools/build_demo.py` | 前端单页双语源码、固件内嵌 gzip 数组与离线模拟器构建脚本 |

---

## 5. CAN 总线与报文仲裁矩阵（修改总线帧前必查）

> **铁律**：向已有 CAN ID 增加新位修改时，必须在现有合成器内叠加，禁止另起发送逻辑造成同 ID 双发冲突！

| CAN ID | 物理总线 | 方向 | 负责模块 | 关键字段 / 仲裁规则 |
| :--- | :--- | :--- | :--- | :--- |
| **`0x2F8`** | `CHASSIS` | RX + TX | `mpp_speed_limit_*.h` | **MPP 主限速帧**（1 Hz，无计数/无校验）：改 `d6[4:0]`（`UI_mppSpeedLimit`，步长 5 km/h）并清 `d6[7]` 与 `d7[4:0]=0x1F`；0 ms 即时跟发 + 100 ms 稳态压制 |
| **`0x238`** | `CHASSIS`（**严禁 BODY TX**） | RX + TX | `mpp_speed_limit_*.h` | 读取 `roadClass`、`controlledAccess`、`dep`、`countryCode`（CN=156 永不修改）；严格单帧 0 ms 跟发改 `d1[4:0]` 并递增 Counter+1 与重算校验和 |
| **`0x3FD` (MUX 1)** | `CHASSIS`（视觉限速可选 `BODY`） | RX + TX | `vehicle_logic.h` + `r79_dms_composition_pure.h` | **核心复用帧**：R79（`bit19=0, bit47=1`）+ DMS（`bit43=0`，含 150 ms 稳态补发）+ 视觉限速屏蔽（`bit49=0`）同一模板合成发送 |
| **`0x370`** | `PARTY` | RX + TX | `can_core.h` + `mode_h_runtime.h` | Torque Nag Killer（Mode H 方向盘扭矩注入） |
| **`0x399` / `0x39B`** | `CHASSIS` / `BODY` | RX + TX | `can_core.h` + `mpp_speed_limit_*.h` + `tsl9_*` + `isa_suppression_pure.h` | AP/FSD 状态读取、`DAS_fusedSpeedLimit` 实时监控、TSL9 Hands-On 降级、ISA 提示音抑制 |
| **`0x334`** | `BODY` | RX + TX | `vehicle_logic.h` + `pedal_map_session_pure.h` + `feifan_super3can.h` | `apDriveProfile`（最高优先）→ `pedalMap` → 底盘扩展 `q1f` |
| **`0x249`** | `BODY` | RX + TX | `stalk_tx_pure.h` + `vehicle_logic.h` + `lighting/lighting_runtime.h` | S3XY 转向灯/变道 + 灯光远光/爆闪/喇叭闪远光（统一 `leftStalkChecksumPure`） |
| **`0x273` / `0x3E9` / `0x2D3`** | `BODY`（`0x2D3` 自适应） | RX + TX | `lighting/lighting_runtime.h` | 雾灯/转向辅助照明/动态刹车灯/急刹双闪（`0x3E9 d0[3:2]`）/AP 雨刮抑制（`0x3E9 d0[7:4] 1..14→0` + `0x273 d7[2:0] 2→1`）/倒车去防眩目（`0x2D3`） |
| **`0x309` → `0x3DB`** | `CHASSIS` | RX + TX | `vehicle_logic.h` + `summon_range_unlock_pure.h` | 召唤无限距离解锁 |
| **`0x082` / `0x347`** | `BODY` | RX + TX | `preheat_runtime.h` | 电池手动预热（自动检测本车 Trip Planning ID） |
| **`0x4F3`** | `BODY` | RX + TX | `seat_memory.h` | 副驾座椅记忆（物理按键优先让出） |
| **`0x229` / `0x678`** | `BODY` | RX + TX | `automatic_shift/*` + `feifan_super3can.h` | SmartShift 自动换挡 / 低速滚轮换挡 |
| **`0x2B6`** | `CHASSIS` | RX + TX | `feifan_super3can.h` | 越野 / 漂移模式 |
| **`0x339`** | `BODY` | TX (单次) | `service_settings.h` | 一键进入服务模式 |

---

## 6. 活跃 Web API 路由速查

- **系统与 OTA**：`/api/profile/status`、`/api/snapshot`、`/api/system/stats`、`/api/system/reboot`、`/api/system/reinit-can`、`/api/system/reset-settings`、`/api/system/reset-nvs-keep-ble`、`/api/system/factory-reset`、`/api/ota/status`、`POST /update`
- **Wi-Fi 与 GPIO**：`/api/wifi/status`、`POST /api/wifi/apply`（`ssid`、`password`，写 NVS `wifiap`）、`/api/wifi/uplink/*`、`/api/can/gpio`（GET/POST/scan/reset）
- **总开关与辅助驾驶**：
  - 总开关：`/api/features/master`（GET / POST `?kill=0|1`）
  - **MPP 地图限速**：`GET/POST /api/mpp-speed/config`（`mode=0..3`、`tier0Enum..tier3Enum`、`tunnelGuardMode=0..2`、`fixedEnum`、`offsetKph=10|20|30`、`lowGuardKph=0|20|25|30`、`minorRoadGuard`、`onlyDuringAp`）
  - **DMS 屏蔽摄像头**：`GET/POST /api/driver-monitoring/config`（`enabled`、`delaySec=0..30`）
  - 视觉限速屏蔽：`/api/vision-control/stats`、`/api/vision-control/update`
  - ISA 抑制：`/api/isa-suppression/config`
  - Nag Killer：`/api/nag/*`
  - 召唤：`/api/summon-range-unlock/config`、`/api/summon/stats`
- **车身、灯光与蓝牙**：`/api/lighting/*`（含 `apWiperOffMode`、`emergHazardKph`、`reverseNoDim`）、`/api/preheat/*`、`/api/seat-memory/*`、`/api/smartshift/*`、`/api/pedalmap/*`、`/api/service-mode/*`、`/api/feifan/*`、`/api/s3xy/*`
- **Wi-Fi 抓包与 AI 一键诊断**：
  - 一站式聚合状态：`GET /api/debug/summary`（单次请求获取系统、CAN、R79、Nag、Summon、DMS、Vision、ISA、MPP、Capture、HomeFast）
  - PSRAM 抓包：`POST /api/capture/start?bus=7&ids=2F8,238,399,3FD&table=1`、`POST /api/capture/stop`、`POST /api/capture/mark`、`GET /api/capture/table?changed=1&limit=1024`、`GET /api/capture/frames?since=0&limit=256`、`GET /api/capture/export.csv`

---

## 7. AI 迭代与实车调试标准工作流

1. **实时只读排查**：连入板子热点（`192.168.4.1`）或 Uplink 局域网 IP 后，优先用 `GET /api/debug/summary` 或 `python tools/p4_wifi_probe.py --host <ip> status` 查看整车状态；逆向未知信号用 `POST /api/capture/start?bus=7&table=1` → `POST /api/capture/mark` → 操作车控 → `GET /api/capture/table?changed=1` 零误差锁定目标 CAN ID 与位偏移。
2. **代码改动规范**：
   - 纯算法/协议编解码放在 `*_pure.h`（零 ESP/Arduino 依赖，易于单测）。
   - 所有 CAN 发送走 `p4CanSendFrame` / `p4CanSend*`，不绕过 `p4MasterKill`。
   - 避免在 `portENTER_CRITICAL` 内部嵌套调用会加其他自旋锁或耗时操作的函数。
   - 改动 `dashboard_source.html` 后必须执行 `build_dashboard.py`、`build_demo.py` 与全量 `node --check`，并确保闭包内新轮询函数导出到 `window`。
3. **编译与 OTA 闭环**：严格按第 1.3～1.4 节执行 16 MB FQBN + `-Wl,--wrap=process_priv_communication` 编译 → `riscv32-esp-elf-nm` 校验双符号 → 确认驻车静止 → 上传 `.ino.bin` 到 `/update` → 重启后核验 `/api/debug/summary`。

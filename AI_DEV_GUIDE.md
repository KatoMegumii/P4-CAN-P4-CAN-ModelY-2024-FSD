# P4-CAN · 2024 Model Y HW4.0 FSD 专属固件开发与维护手册 (`AI_DEV_GUIDE.md`)

> **文档定位**：本文档为本仓库的完整工程上下文与架构速查手册，专为后续 **AI 辅助迭代** 与 **作者二次开发** 编写。下次修改功能、排查 CAN 冲突或新增模块前，先读此文档即可快速定位所有核心文件、总线仲裁规则、API 与编译流程，无需重新通读全仓。

---

## 1. 目标车辆与硬件锁定约束

| 项目 | 锁定值 / 说明 |
| :--- | :--- |
| **目标车型** | **2024 款 Tesla Model Y（老款车身 / 非焕新 Juniper）· HW4.0 · 已购 FSD** |
| **固件版本号** | `v3.35.3-MY24-HW4-FSD`（定义于 `P4-CAN-Universal-v3.35.3.ino`） |
| **Profile / Topology** | 永久锁定 `VEHICLE_MODEL_Y_LEGACY` (`3`) + `VEHICLE_TOPOLOGY_TRIPLE_STANDARD` (`2`) + `TURN_SIGNAL_STALK` (`1`) |
| **启动行为** | `vehicleProfileSetupMode` 恒为 `false`，`setup()` 调用 `vehicleProfileEnsureFixedModelY2024()` 自动锁定配置并直接初始化三路 CAN，无首次开机车型选择向导 |
| **R79 策略** | HW4.0 专用默认策略（`bit47=1`、`bit18=STOCK`、Mode 1 立即回声、2 ms 等待、MUX2+150 ms 重注入、AP 控制关、人工驾驶关）；**已移除前端「设置 → R79」配置面板**（底层 `0x3FD MUX1` 引擎与 `/api/r79/*` 保留以支撑 DMS/视觉限速及首页状态卡） |
| **转向拨杆类型** | 实体拨杆（`0x249`），无无拨杆（`0x3C2`）逻辑 |
| **主控与无线硬件** | ESP32-P4 + ESP32-C6 / C5（ESP-Hosted SDIO `18/19/14–17/54`）、32 MB Flash + PSRAM、3 × SN65HVD230 CAN 收发器 |
| **三路 CAN 默认映射** | `CAN 1 = BODY`（TWAI 0，TX GPIO4 / RX GPIO5）<br>`CAN 2 = CHASSIS`（TWAI 1，TX GPIO26 / RX GPIO27）<br>`CAN 3 = PARTY`（TWAI 2，TX GPIO2 / RX GPIO3）<br>均固定 `500 kbit/s`，可在「设置 → CAN GPIO」重映射或自动扫描 |

### 严禁重新引入的红线（Design Guardrails）
1. **不重新引入其他车型适配**：Model Y L（含总线上移/交换、87.5% 采样点、只听隔离、主驾车窗实验）、Model Y Juniper、Model 3 Highland、Model 3 Legacy、旧版 `Party + Chassis` 双线拓扑、无拨杆 `0x3C2`、R79 HW3 选项。
2. **不重新引入任何 EAP 破解/高风险欺骗功能**：
   - `0x331` 封禁恢复 / TLSSC 免重启补发（`feifan_eap_norestart.h`）
   - `0x3FD MUX0` TLSSC 红绿灯注入
   - `0x3F8` ULC 免确认变道 / 非高速 ALC / ULC 非高速 / 盲区激进模式
   - `0x293` 标准 AP 自动变道破解
   - `0x24A` NOA 自动转向灯（Auto Blinker）与车门键取消
   - `Continuous AP` 变道后自动重接 AP
   - `FSD Visualization` 强开可视化（会阻断 AP）
   - `0x238 / 0x7FF` 国家/地图区域伪装（Country / Map Override）
3. **所有新增 CAN TX 必须经由 `p4CanSend*` 出口**：确保「实验 → 全部功能总开关（Master Kill / `p4MasterKill`）」始终是板子所有 CAN 发送的唯一硬闸门。

---

## 2. 编译、前端构建与验证流程

### 2.1 修改前端面板后的标准重建顺序
所有前端页面均在单文件 **`dashboard_source.html`** 中维护，切勿直接手改 `index_html.h` 或 `dashboard_demo.html`：

```powershell
# 1. 生成固件内嵌 gzip 头文件（dashboard_source.html -> index_html.h）
python tools/build_dashboard.py

# 2. 生成离线浏览器预览页（dashboard_source.html -> dashboard_demo.html）
python tools/build_demo.py
```

### 2.2 前端静态校验（推荐每次改 UI 后执行）
- 用 `node --check` 逐块校验 `dashboard_source.html` 内所有 `<script>` 标签语法。
- 扫描所有 `/api/...` 调用确保均已在 `web_api.h` / `feifan_api.h` / `lighting/lighting_web.h` / `automatic_shift/gear_shift_web.h` / `seat_memory.h` 注册。
- 用浏览器打开 `dashboard_demo.html`（或本地 `python -m http.server 8765`）验证首页 / 设置 / 实验三页无控制台报错。

### 2.3 ESP32-P4 固件编译命令
- **推荐核心**：Arduino-ESP32 `3.3.12` 或 `3.3.13`（`p4_twai_hal_v1.c` 与 `p4_twai_driver.c` 已加 `#ifndef TWAI_HAL_EVENT_TX_BUFF_FREE` 兼容宏，两个版本均可直接编译通过）。
- **FQBN**：
  ```text
  esp32:esp32:esp32p4:ChipVariant=postv3,FlashSize=32M,PartitionScheme=app5M_fat24M_32MB,PSRAM=enabled,USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=qio
  ```
- **注意（Arduino CLI 目录名约束）**：主 `.ino` 文件名为 `P4-CAN-Universal-v3.35.3.ino`。如果仓库所在文件夹名不是 `P4-CAN-Universal-v3.35.3`，直接对目录执行 `arduino-cli compile` 会报找不到主文件；在 Windows 上用 `mklink /J P4-CAN-Universal-v3.35.3 <repo_path>` 建一个临时目录联接再编译即可：
  ```powershell
  & "C:\Program Files\Arduino CLI\arduino-cli.exe" compile `
    --fqbn "esp32:esp32:esp32p4:ChipVariant=postv3,FlashSize=32M,PartitionScheme=app5M_fat24M_32MB,PSRAM=enabled,USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=qio" `
    --output-dir build_out `
    "<path-to-P4-CAN-Universal-v3.35.3>"
  ```
- **当前已验证基线指标**：
  - `dashboard_source.html`：`715,145 B` → `index_html.h` gzip：`212,209 B`
  - 固件 Sketch：`1,694,100 B`（占 4.5 MB App 分区 **35%**，较原版 1,919,198 B 瘦身 ~220 KB）
  - 全局静态内存（DRAM）：`164,104 B`（50%），剩余 `163,576 B`

---

## 3. 代码架构与文件职责总表

### 3.1 入口与核心总线层
| 文件 | 职责 |
| :--- | :--- |
| `P4-CAN-Universal-v3.35.3.ino` | `FW_VERSION`、全部头文件 include 顺序、`setup()` 初始化（NVS、锁定 MY24 配置、加载各功能配置、初始化 CAN / BLE / Wi-Fi / WebServer / FreeRTOS 任务） |
| `vehicle_profile.h` | 锁定 `Model Y 2024 HW4.0`（`VEHICLE_MODEL_Y_LEGACY`、`BODY+CHASSIS+PARTY`、`STALK`）、`vehicleProfileEnsureFixedModelY2024()`、能力查询宏/函数 |
| `p4_can.h` / `p4_can_mode_pure.h` | 3 路 TWAI 初始化、TX 统一出口 `p4CanSendA/B/C/Bus`、`p4MasterKill` 硬闸门、`p4CanBusA()=P4_BODY`、`p4CanBusB()=P4_CHASSIS`、`p4CanBusExtra()=P4_PARTY` |
| `p4_twai_driver.c` / `p4_twai_hal_v1.c` / `p4_twai_priority.h` / `p4_twai_diag.c` | 定制 ESP32-P4 TWAI 底层驱动（支持 R79 优先发送队列、0x3FD MUX1 立即发送、驱动错误计数；已兼容 IDF 5.5 / Arduino-ESP32 3.3.13） |
| `can_gpio_pure.h` / `can_gpio_runtime.h` / `pin_config.h` | 三路 CAN TX/RX 引脚白名单、NVS 持久化与电平自动扫描 |
| `p4can_core_state.h` / `p4can_forward.h` | 跨模块共享状态变量、互斥锁、前置函数声明 |
| `can_core.h` | `canATask` / `canBTask` / `canCTask` 接收分发、Torque Nag 实时扭矩发送、`TSL9` 0x39B/0x399 降级处理、`ISA` 限速提醒抑制 |
| `can_runtime.h` | 周期调度 `canSupervisorTask`、总线离线/恢复守护、CAN 流量活性检测、各功能周期 `service()` 调用入口 |
| `runtime_gate_pure.h` / `das_status_pure.h` / `ap_display_hold_pure.h` / `tesla_can_fields_pure.h` | AP/NOA/FSD 状态机解析（`dasAutopilotState4`：3/4=Autosteer、5=NOA、6=FSD）、挡位/车速/新鲜度门控纯逻辑 |

### 3.2 FSD / 辅助驾驶核心模块
| 文件 | 职责 |
| :--- | :--- |
| `vehicle_logic.h` | **主业务逻辑中枢**：R79 (`0x3FD MUX1`) 实时改写与周期重注入、DMS Disable（含 0–30s 延时启动）、Vision Speed Control Disable (`bit49=0`)、R79 AP/人工门控、Summon 会话/优先队列与 `0x309→0x3DB` 召唤距离解锁、PedalMap + AP Drive Profile (`0x334`)、S3XY `0x249` 直发转向灯/AP 变道 |
| `r79_fixed_policy_pure.h` / `r79_dms_composition_pure.h` | R79 固定策略（HW4 `bit47=1`、`bit19=0`、`bit18` 可选）与 DMS (`bit43`) / Vision (`bit49`) 组合字节构建及校验和计算 |
| `vision_speed_control_pure.h` | 视觉限速屏蔽门控与 `0x3FD MUX1 bit49=0` 纯函数 |
| `isa_suppression_pure.h` | ISA 限速提示音抑制（`0x399`）纯函数 |
| `mode_h_pure.h` / `mode_h_runtime.h` | Nag Killer **Mode H** 拟人方向盘扭矩引擎（反向载波 + 80%/20% 偏置主峰 + 驻车载波/硬暂停 + 视觉警告救援） |
| `tsl9_hands_on_0x399_pure.h` / `tsl9_input_scheduler_pure.h` | TSL9 Hands-On 降级（V8.2 `4→1` / 扩展 `2/3/4→1`）与滚轮输入辅助调度 |
| `summon_state_pure.h` / `summon_range_unlock_pure.h` | 智能召唤状态机（`ACA` / `SPR` / 挡位确认）与 `0x309 → 0x3DB` 距离解锁 |
| `pedal_map_session_pure.h` | 本次驾驶油门踏板响应（`STOCK / CHILL / SPORT / PERFORMANCE`）与 AP 加速回收的 `0x334` 仲裁 |
| `stalk_tx_pure.h` | 精简左拨杆 `0x249` 校验和与 S3XY 转向灯/AP 变道发送状态（原 `auto_blinker_pure.h` 移除后单独保留） |

### 3.3 车身、热管理、灯光、座椅、自动换挡与蓝牙按键
| 文件 | 职责 |
| :--- | :--- |
| `preheat_pure.h` / `preheat_runtime.h` | 电池手动预热（`BODY` 总线 `0x082` / `0x347` 跟帧触发 + 温度目标自动停机 + 热泵/水泵/八通阀/定子加热全链路遥测） |
| `lighting/lighting_runtime.h` / `lighting/lighting_reference_pure.h` / `lighting/lighting_web.h` | 实体拨杆 `0x249` + 车身 `0x273` / `0x3E9` 跟帧灯光引擎（40ms 跟帧窗口 + `0x273` 回显过滤 + 3 次失败熔断） |
| `seat_memory.h` / `seat_memory_pure.h` | 副驾座椅四轴位置解析（`0x4F3`）与无人/有人位记忆、系安全带自动后移、物理开关让出 |
| `automatic_shift/gear_shift_*.h` | SmartShift 自动换挡（踩刹车确认 + 雷达/转向候选 + `0x229`/`0x678` 模板发送，已锁定老款 Model Y） |
| `feifan_battery.h` / `feifan_body_state.h` | 首页只读遥测：高压 BMS（`0x292 / 0x33A / 0x132 / 0x332 / 0x3B6`）与门盖/灯光/转角（`0x102 / 0x103 / 0x2E1 / 0x25D / 0x3F5 / 0x129`） |
| `feifan_super3can.h` / `feifan_native.h` / `feifan_service.h` | 底盘与动力扩展（越野 `0x2B6`、ESP 漂移 `0x2B6`、动力狂暴 `0x334`、低速滚轮换挡 `0x229`） |
| `service_settings.h` | 一键进入维护模式（仅保留单次发送 `0x339`） |
| `s3xy_ble.h` / `s3xy_notify_pure.h` / `p4_ble_crypto.h` / `p4_ble_security.h` / `src/p4_tinycrypt/*` | S3XY 物理蓝牙按键 BLE 配对、3D49 身份持久化、自动重连与按键动作触发 |

### 3.4 抓包、诊断、网络与 Web 面板
| 文件 | 职责 |
| :--- | :--- |
| `can_research_capture.h` / `can_research_capture_pure.h` | PSRAM 多段只读 CAN 研究抓包器（`SNAPSHOT` / `RAW_TRANSITION`、PRE/POST 窗口、4 标签、CSV 导出） |
| `r79_timing_capture*.h` / `r79_timing_driver.h` / `r79_timing_web.h` | R79 收发时序 + CAN 2 错误联合抓包器 |
| `feifan_capture.h` / `driver_monitor_capture*.h` / `can_usb_logger*.h` | **Wi-Fi 实时 CAN 抓包与在线 Diff 引擎**（2 MB PSRAM / 131,072 帧、最多 16 个 ID 过滤、三路总线全量 `ffCapObserve` 挂载、`since=` 游标实时流、2048 槽 Live CAN ID 字节变化 Diff 表）、DMS 专项抓包、USB CDC 串口 CAN 日志 |
| `tools/p4_wifi_probe.py` | 零依赖 Python 3 Wi-Fi 远程调试与 CAN 逆向 CLI（支持 `status`、`table`、`diff`、`capture`、`stream`、`dump-all`，可直接由 AI 或开发者通过 Wi-Fi AP / Uplink 局域网 IP 调用） |
| `can_error_journal*.h` / `can_busoff_persistence*.h` / `can_error_hooks.h` | CAN 驱动错误日志与 BUS OFF NVS 持久化取证 |
| `p4_network.h` / `p4_uplink.h` | Wi-Fi AP（纯 AP 不发网关/DNS 保留手机蜂窝上网）+ STA 上游中继（NAPT） |
| `web_api.h` / `feifan_api.h` | HTTP REST API、`/api/snapshot` 聚合快照、OTA `/update`、静态面板 gzip 下发 |
| `dashboard_source.html` / `index_html.h` / `dashboard_demo.html` / `tools/build_dashboard.py` / `tools/build_demo.py` | 前端单页双语面板源码、内嵌 gzip 数组与离线模拟器构建脚本 |

---

## 4. CAN 总线与报文仲裁矩阵（二次开发必读）

> **铁律**：在给已有 CAN ID 增加新位修改时，**必须**在现有合成器内叠加，禁止另起一套发送逻辑造成同一 ID 双发冲突！

| CAN ID | 物理总线 | 方向 | 负责模块 | 关键字段 / 共享仲裁规则 |
| :--- | :--- | :--- | :--- | :--- |
| **`0x3FD` (MUX 1)** | `CHASSIS`（视觉限速可选 `BODY`） | RX + TX | `vehicle_logic.h` + `r79_dms_composition_pure.h` | **核心复用帧**：<br>• R79：`bit19=0`、`bit47=1`（HW4 锁定）、`bit18` 可选原厂/0<br>• DMS Disable：`bit43=0`（AP 激活且过延时后生效）<br>• Vision Speed Control：`bit49=0`（AP 激活时生效）<br>三者在同一模板上合成并统一重算 CRC/Counter 后发送 |
| **`0x370`** | `PARTY` | RX + TX | `can_core.h` + `mode_h_runtime.h` | Torque Nag Killer（Mode A/B/C/H 方向盘扭矩注入）；检测到 `0x399` 接管时自动安全退避 |
| **`0x399` / `0x39B`** | `CHASSIS` (`0x399`) / `BODY` (`0x39B`) | RX + TX | `can_core.h` + `tsl9_*` + `isa_suppression_pure.h` | • AP/NOA/FSD 状态读取（`dasAutopilotState4`）<br>• TSL9 Hands-On 降级（老款 Model Y 可选 `BODY 0x39B` 或 `CHASSIS 0x399`）<br>• ISA 限速提示音抑制（`CHASSIS 0x399`） |
| **`0x334`** | `BODY` | RX + TX | `vehicle_logic.h` + `pedal_map_session_pure.h` + `feifan_super3can.h` | **共享加速/回收帧**：<br>• `apDriveProfile`（AP 内强制 Chill + 指定回收）优先级最高<br>• 退出 AP 后交还给 `pedalMap`（本次行程临时踏板响应）<br>• 与底盘扩展 `q1f`（动力狂暴 byte0=FF）共用，勿同时开 |
| **`0x249`** | `BODY` | RX + TX | `stalk_tx_pure.h` + `vehicle_logic.h` + `lighting/lighting_runtime.h` | **共享左拨杆帧**：<br>• S3XY 物理按键直接发送左右转向灯 / AP 左右变道<br>• 灯光模块 AP 强制远光 / 远光爆闪 / 喇叭闪远光<br>• 统一使用 `leftStalkChecksumPure` 校验和 |
| **`0x273` / `0x3E9` / `0x2D3`** | `BODY`（`0x2D3` 自动适配 `BODY/CHASSIS`） | RX + TX | `lighting/lighting_runtime.h` | 灯光与行车自动化合成帧：<br>• `0x273`：前/后雾灯、转向辅助照明、AP 强力雨刮抑制（`d7[2:0] AUTO→OFF`）<br>• `0x3E9`：AP 远光、近光跟随、动态刹车灯（`d2 bit6`）、急刹自动双闪（`d0[3:2]`）、AP 自动雨刮抑制（`d0[7:4]=0`）<br>• `0x2D3`：倒车夜间临时覆写昼夜/太阳高度角（`UI_isSunUp=1, +30°`）以关闭外后视镜防眩目 |
| **`0x309` → `0x3DB`** | `CHASSIS` | RX + TX | `vehicle_logic.h` + `summon_range_unlock_pure.h` | 召唤距离解锁（仅实验室开关开启且满足条件时覆盖） |
| **`0x082` / `0x347`** | `BODY` | RX + TX | `preheat_runtime.h` | 电池手动预热（跟帧检测本车使用的 Trip Planning ID，自动适配 HW4 `0x347` 或经典 `0x082`） |
| **`0x4F3`** | `BODY` | RX + TX | `seat_memory.h` | 副驾座椅位置读取与四轴驱动；监测到物理开关按下立刻让出控制权 |
| **`0x229` / `0x678`** | `BODY` | RX + TX | `automatic_shift/*` + `feifan_super3can.h` | SmartShift 自动换挡（`0x229` V12 / `0x678` V13-14）与底盘扩展低速滚轮换挡 `q1g` |
| **`0x2B6`** | `CHASSIS` | RX + TX | `feifan_super3can.h` | 底盘扩展：越野模式 (`60 00 00`)、ESP 关闭/漂移 (`46 00 00`) |
| **`0x339`** | `BODY` | TX (单次) | `service_settings.h` | 一键进入车辆维护模式（不自动重放） |
| **`0x292 / 0x33A / 0x132 / 0x332 / 0x3B6 / 0x312 / 0x3A1 / 0x201 / 0x321 / 0x2E5 / 0x266 / 0x252`** | `BODY` / `CHASSIS` | 只读 RX | `feifan_battery.h` + `preheat_runtime.h` | SOC、续航、总电压/电流/功率、单体电芯压差、电池温度、里程、热管理全套传感器 |
| **`0x102 / 0x103 / 0x2E1 / 0x25D / 0x3F5 / 0x129 / 0x3E3`** | `BODY` / `CHASSIS` | 只读 RX | `feifan_body_state.h` + `lighting_runtime.h` | 车门/前后备箱/充电口盖、后视镜折叠、外灯光、方向盘转角、后雾灯实车状态 |

---

## 5. NVS 持久化命名空间速查

| 功能 | 重置策略说明 |
| :--- | :--- |
| **Reset Feature Settings (`/api/system/reset-settings`)** | 清空功能设置（Nag、R79、DMS、ISA、视觉限速、召唤解锁、预热、灯光、座椅、自动换挡等），**保留** Wi-Fi 配置、BUS OFF 取证、S3XY 蓝牙按键配对与键位映射 |
| **Reset NVS · Keep BLE (`/api/system/reset-nvs-keep-ble`)** | 清空 Wi-Fi 与全部功能配置，**保留** S3XY 注册表、按键映射与 BLE Bond；重启后直接按 2024 Model Y HW4.0 启动 |
| **Factory Reset (`/api/system/factory-reset`)** | 清空全部 NVS 与 BLE Bond；重启后自动以 2024 Model Y HW4.0 出厂默认配置启动 |

---

## 6. 活跃 Web API 路由分组

- **系统与档案**：`/api/profile/status`、`/api/snapshot`（`home-fast` / `home-slow` / `settings-lite` / `heartbeat` / 单组查询）、`/api/system/stats`、`/api/system/reboot`、`/api/system/reinit-can`、`/api/system/reset-stats`、`/api/system/reset-settings`、`/api/system/reset-nvs-keep-ble`、`/api/system/factory-reset`、`/api/ota/status`、`/update`
- **Wi-Fi 与 GPIO**：`/api/wifi/status`、`/api/wifi/update`、`/api/wifi/uplink/*`、`/api/can/gpio`（GET/POST/scan/reset）
- **总开关与功能开关**：`/api/features/status`、`/api/features/master`、`/api/features/lab`、`/api/features/s3xy`、`/api/features/preheat`、`/api/features/ap-drive-profile`
- **FSD / 辅助驾驶**：
  - Nag Killer：`/api/nag/config`、`/api/nag/stats`、`/api/nag/mode`、`/api/nag/h-variant`、`/api/nag/update`、`/api/nag/reset`、`/api/nag/h-profile/*`
  - DMS Disable：`/api/driver-monitoring/config`（GET/POST `enabled` / `delaySec` 0–30）
  - 视觉限速屏蔽：`/api/vision-control/stats`、`/api/vision-control/update`（兼容 `/api/lab/vision-control/*`）
  - ISA 抑制：`/api/isa-suppression/config`
  - R79：`/api/r79/stats`、`/api/r79/update`、`/api/r79/ap-control/*`、`/api/r79/timing/*`
  - 召唤：`/api/summon-range-unlock/config`、`/api/summon/stats`
- **车身与驾驶扩展**：`/api/pedalmap/*`、`/api/preheat/*`、`/api/lighting/*`、`/api/seat-memory/*`、`/api/smartshift/*`、`/api/service-mode/stats`、`/api/service-mode/enter`、`/api/feifan/*`（车身遥测与底盘扩展）
- **S3XY 物理按键**：`/api/s3xy/*`（stats、bluetooth-enable/disable、auto-enable/disable、scan、pair、device/*、reset-all、log.csv）
- **抓包与远程调试（Wi-Fi 直连）**：
  - 实时抓包与在线 Diff：`/api/capture/status`、`POST /api/capture/start`（`bus=BODY,CHASSIS,PARTY`、`ids=0x249,0x3FD,...` 最多 16 个、`table=1`）、`POST /api/capture/stop`、`/api/capture/frames`（支持 `since=<seq>` 游标分页、`limit` 最大 256）、`/api/capture/csv`、`GET/POST /api/capture/table`（`bus`、`changed=1`、`id`、`on=1|0`、`clear=1`）、`POST /api/capture/mark`（记录当前所有 ID 字节基线用于 Diff）
  - 一键状态聚合：`/api/debug/summary`（单次 HTTP 拉取系统/CAN/R79/Nag/Summon/DMS/Vision/ISA/Capture/HomeFast 全量状态）
  - 专项抓包与日志：`/api/researchcapture/*`、`/api/drivermonitor/*`、`/api/system/boot-capture.csv`、`/api/system/can-errors.json`、`/api/system/cana-tx.csv`、`/api/system/canb-tx.csv`

---

## 7. 后续新增功能的标准操作配方（Recipes）

### 配方 A：通过 Wi-Fi 直接逆向/验证 2024 Model Y HW4.0 的 CAN 信号（AI / PC 推荐工作流）
1. **联网方式（二选一）**：
   - **纯 AP 直连**：电脑连上板子 Wi-Fi，默认 `--host 192.168.4.1`。
   - **推荐（AI 协同不断网）**：在板子 Web 面板「设置 → Wi-Fi 中继（Uplink）」让板子连入手机热点或家里 Wi-Fi，获取板子局域网 IP（如 `192.168.x.y`），电脑与板子同网段即可同时上网调用 AI 并直连板子抓包。
2. **使用零依赖 CLI `tools/p4_wifi_probe.py` 直接操作**：
   ```powershell
   # 一键查看整车 CAN 活性、R79/DMS/Vision/Nag/电池状态
   python tools/p4_wifi_probe.py --host 192.168.4.1 status

   # 找某个未知车控信号：自动标记基线 -> 实车按一下开关 -> 自动列出发生字节变化的 CAN ID 与精确 bit XOR 差异
   python tools/p4_wifi_probe.py --host 192.168.4.1 diff --bus BODY

   # 多 ID 过滤抓取 15 秒并自动保存 CSV（支持最多 16 个 ID，2 MB PSRAM 环形缓冲）
   python tools/p4_wifi_probe.py --host 192.168.4.1 capture --bus CHASSIS --ids 0x3FD,0x399 --duration 15 --out chassis.csv

   # 实时流式监听指定 ID（类 candump 体验）
   python tools/p4_wifi_probe.py --host 192.168.4.1 stream --bus CHASSIS --ids 0x3FD

   # 一键打包导出全套诊断 JSON + CSV（含错误日志、TX 日志、启动抓包、研究抓包）
   python tools/p4_wifi_probe.py --host 192.168.4.1 dump-all --out ./diag_dump
   ```
3. （备选）若需在车上用手机直接分四段采样，仍可使用面板「实验 → CAN 抓包」（`RAW TRANSITION` 模式）导出 `CAN_Research_Capture.csv`。
4. 确认物理总线（`BODY / CHASSIS / PARTY`）、CAN ID、DLC、是否含 Counter/Checksum 或 MUX 多路复用位，以及是否与第 4 节中已有 TX ID 冲突。

### 配方 B：安全新增一个 CAN 注入/控制功能
1. **纯逻辑层**：新建 `xxx_pure.h`（无 Arduino/ESP 依赖），实现帧解析、安全门控、字节修改与校验和计算。
2. **运行时接入**：
   - 在 `can_core.h` 对应总线 RX 回调中喂入原车模板帧（不要凭空造帧，优先跟帧改写）。
   - 在 `vehicle_logic.h` 或独立 `xxx_runtime.h` 中实现 NVS 读写、发送调度，**统一通过 `p4CanSendA/B/C` 发送**（自动受 `p4MasterKill` 总开关保护）。
   - 在 `P4-CAN-Universal-v3.35.3.ino` 的 `setup()` 加载 NVS，并在 `web_api.h` 的 `httpResetFirmwareSettings` / `factoryResetAllNvs` 中补齐重置逻辑。
3. **Web API 与 UI**：
   - 在 `web_api.h` 注册 `/api/xxx/stats` 和 `/api/xxx/update`（高风险项加 `httpRequireLab()` 门控）。
   - 在 `dashboard_source.html` 添加入口行与 `<section class="panel" id="panelXxx">`、更新 `pollTick()` 与 `openPanel()`，并在 `tools/build_demo.py` 中补充对应 mock。
4. **重建与验证**：执行第 2 节的 `build_dashboard.py`、`build_demo.py`、`node --check` 校验和 `arduino-cli compile`。

### 配方 C：新增 S3XY 物理按键动作
1. 在 `s3xy_ble.h` 的 `S3xyAction` 枚举与名称映射表（`s3xyActionName` / `s3xyParseAction`）及按键分发 switch 中新增动作。
2. 在 `dashboard_source.html` 的 `actionOptions` 数组中追加 `['action_key', 'Action Label']`。
3. 重新生成 `index_html.h` / `dashboard_demo.html` 并编译。

---

## 8. 相对上游已删除文件清单（历史记录）

以下 12 个文件已在定制 2024 Model Y HW4.0 FSD 时彻底删除：
- `feifan_eap_norestart.h`（`0x331` 免重启 EAP 缓存/租约任务）
- `fsd_settings.h`、`FSD_SETTINGS.md`（FSD 可视化实验注入）
- `auto_blinker_pure.h`（NOA 自动转向灯；`0x249` 校验和已精简抽出至 `stalk_tx_pure.h`）
- `auto_lane_change_enable_pure.h`（`0x293` 标准 AP 自动变道破解）
- `ulc_compositor_pure.h`（`0x3F8` ULC 免确认/非高速/盲区合成器）
- `continuous_ap_fsm_pure.h`、`continuous_ap_runtime.h`、`can_input_arbitration.h`（连续 AP）
- `country_override_pure.h`（`0x238 / 0x7FF` 国家/地图区域伪装）
- `driver_window_lab_pure.h`（Model Y L 专属车窗实验）
- `feature_config_migration_pure.h`（旧版 ULC/AutoLC/AutoBlinker 配置迁移）

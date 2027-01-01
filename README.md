# P4-CAN · 2024 Model Y HW4.0 FSD 专属开源固件

基于 **ESP32-P4**（三路 CAN 收发器）的 **2024 款 Tesla Model Y（老款车身 / 实体转向拨杆 / HW4.0 / 已购 FSD）** 专属精简与增强定制固件。  
所有核心功能均已在实车（2024 Model Y HW4.0 + `WT9932P4C61-TINY` 三路 CAN 底板）上完成闭环测试与抓包验证。

> **给开发者与 AI 编程助手（Cursor / Claude Code / Antigravity / Codex 等）**：  
> 完整编译参数、**ESP32-C61 防变砖要点**、实车 CAN 协议备忘、总线仲裁矩阵与二次开发指南，请务必先阅读 **[AI_DEV_GUIDE.md](AI_DEV_GUIDE.md)**。

---

## 一、项目定位与车型兼容性

1. **实车开箱验证车型**：本项目围绕 **2024 款老款车身 Model Y（HW4.0 / 实体转向拨杆 / 已购 FSD）** 完成三路 CAN（`BODY` / `CHASSIS` / `PARTY`，500 kbit/s）全链路实车路试与抓包验证，开机直连无需首次车型向导。
2. **其他 HW4.0 车型兼容性与社区适配（焕新 Y Juniper / 焕新 3 Highland 等）**：
   - **智驾域核心功能高度通用**：同属 HW4.0 平台的车型，CHASSIS / PARTY 侧智驾核心功能（**MPP `0x2F8` 限速修改、DMS 屏蔽摄像头 `0x3FD`、视觉限速屏蔽、Nag Killer、ISA 抑制、召唤距离解锁**）底层协议高度相近，**可直接实测验证**。
   - **车身与交互差异欢迎自助适配**：实体拨杆灯光（`0x249` vs 无拨杆 `0x3C2`）、SmartShift 换挡与部分 BODY 侧区域控制器信号在不同车身改款间存在差异（Model Y L 的总线上移/采样点拓扑亦不同）。本项目内置 **2 MB PSRAM Wi-Fi 抓包 + 实时字节 Diff 表 + `tools/p4_wifi_probe.py` + `AI_DEV_GUIDE.md`**，非常欢迎其他 HW4.0 车主和开发者实车抓包适配并提交 PR！
3. **零 EAP 破解精简 + 唯一安全闸门**：移除了高风险 EAP 破解与区域/国家伪装逻辑；所有 CAN 发送统一经由 `p4CanSend*`，网页「实验 → 全部功能总开关（Master Kill）」可随时一键切断全部总线发送，切为纯只读监听/抓包模式。

---

## 二、核心功能一览

### 1. FSD / 辅助驾驶增强（「设置 → 辅助驾驶」）
- **MPP 智能地图限速修改（实车验证生效）**：
  - 实车抓包确认 2024 HW4.0 主用 **`CHASSIS 0x2F8` (`UI_mppSpeedLimit`)** 承载 MPP 地图限速（1 Hz、无计数/无校验），配合 **`CHASSIS 0x238`** 单帧跟发（保留原车国家码 `CN=156`）与 **`0x399` (`DAS_fusedSpeedLimit`)** 实时闭环监控。
  - **4 段智能抬升（默认推荐，只抬高不压低，四档均可在网页自定义）**：
    - 支路 / 小路档（原车 `≤ 50`）→ 默认 `60 km/h`（可选 `50 / 60 / 70`）
    - 城区主干道档（`55 ~ 70`）→ 默认 `70 km/h`（可选 `60 / 70 / 80`）
    - 快速路 / 高架档（`75 ~ 100`）→ 默认 `100 km/h`（可选 `80 / 90 / 100 / 110`）
    - 高速档（`> 100`）→ 默认 `120 km/h`（可选 `110 / 120 / 130 / 140 / 无限速`）
  - **高架 / 隧道防骤降**：识别封闭道路（`UI_controlledAccess`）与巡航车速（`≥ 65 km/h`），高架 80（拉到 100）突遇 60 隧道时可选「**维持高架档**」或「**温和回落到 90**」防止急刹；遇匝道 `≤ 50` 或减速 `< 55 km/h` 持续 3 秒自动退出。
  - **防闪降滤波 & 地库保护**：`0 ms` 收帧即时跟发 + 100 ms 稳态压制 + **2.5 秒下调防抖**（过滤路过地库口/辅路瞬时闪 30 漂移）+ 慢速时低速区/内部路（Class 6）与学校区自动透传。
  - 另支持 **「原车 + 增量（+10/+20/+30 km/h，带封顶）」** 与 **「固定限速」** 模式。
- **屏蔽座舱摄像头监控（DMS Disable）**：AP/FSD 期间注入 `0x3FD MUX1 bit43=0`，增加 **150 ms 稳态补发**防止车机高频原车帧漏出画面，支持 `0–30 s` 延迟可调。
- **防提醒（Nag Killer）**：支持 Mode H 拟人方向盘扭矩（`0x370`）与 TSL9 Hands-On 降级（`0x399 / 0x39B`）。
- **屏蔽视觉限速**：AP 期间注入 `0x3FD MUX1 bit49=0`，推荐与 MPP 地图限速修改搭配使用。
- **关闭 FSD 强制自动雨刮**：AP/FSD 期间抑制 `0x3E9` DAS 雨刮请求及 `0x273` 自动雨刮状态。
- **ISA 限速提示音抑制**：抑制 `CHASSIS 0x399` 超速提示音。
- **解锁召唤距离**：`0x309 → 0x3DB` 突破原厂召唤距离限制。
- **AP 加速与回收 / 本次行程踏板响应**：按需切换 `0x334` 加速与能量回收配置。

### 2. 行车安全、灯光与车身舒适扩展
- **急刹自动双闪**：D 挡时速达到阈值（`40 / 50 / 60 km/h`）急刹自动点亮 `0x3E9` 双闪并保持 3.5 秒后自动熄灭。
- **倒车外后视镜防眩目临时关闭**：夜间挂 R 挡自动跟帧覆写 `0x2D3` 光照状态，提升夜间倒车后视镜清晰度。
- **实体拨杆灯光引擎**：AP 强制远光、远光爆闪、转向辅助前雾灯、喇叭闪远光、倒车后雾灯、动态刹车灯等。
- **电池手动预热与热管理遥测**：主动触发电池加热（自动适配 `0x347 / 0x082`）+ 温度目标自动停机 + 热泵/水泵/八通阀/定子加热全链路实时看板。
- **副驾座椅记忆**（`0x4F3` 四轴记忆、系安全带自动移动、物理开关优先让出）、**SmartShift 自动换挡**、**底盘扩展**（越野/漂移/狂暴/低速滚轮换挡）、**一键服务模式**、**S3XY 蓝牙物理按键**。
- **首页实时车体与 BMS 看板**：车门/前后备箱/充电口、胎压、SOC、总压/电流/功率、单体压差与电池温度。

### 3. Wi-Fi 远程 CAN 抓包与在线 Diff 调试工具
- **2 MB PSRAM 环形抓包器**：支持 131,072 帧无丢包录制、最多 16 个 CAN ID 过滤、三路总线独立筛选与 CSV 整段导出（`/api/capture/export.csv`）。
- **2048 槽实时 CAN ID 字节变化 Diff 表**：一键标记基线 → 实车操作 → 自动高亮所有变化的 CAN ID 与精确 bit 差异。
- **零依赖 PC 调试 CLI**：`tools/p4_wifi_probe.py`，支持 `status` / `table` / `diff` / `capture` / `stream` / `dump-all`，平时关闭抓包零额外功耗。

---

## 三、硬件支持与默认接线

本固件默认适配 **`WT9932P4C61-TINY`（ESP32-P4 v3.2 + ESP32-C61，16 MB Flash / 32 MB PSRAM）+ 3-CH CAN Carrier 底板**；也兼容其他 ESP32-P4 + C6/C5 三路 CAN 开发板（可在网页 **「设置 → CAN GPIO」** 中自由重映射引脚或自动扫描，若芯片/Flash 不同需对应调整编译 FQBN，详见 [AI_DEV_GUIDE.md](AI_DEV_GUIDE.md)）。

### 默认接线表（`WT9932P4C61-TINY` + 3-CH CAN Carrier）

| 逻辑总线 | TWAI 控制器 | 底板丝印 | 默认 TX | 默认 RX | Model Y X179 线束参考色标 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **CAN 1 · BODY** | TWAI 0 | `C1 (1H/1L)` | GPIO4 | GPIO5 | 绿 / 绿白（Pin 14 / 13） |
| **CAN 2 · CHASSIS** | TWAI 1 | `C3 (3H/3L)` | GPIO6 | GPIO3 | 棕 / 棕白（Pin 10 / 9） |
| **CAN 3 · PARTY** | TWAI 2 | `C2 (2H/2L)` | GPIO20 | GPIO21 | 黄 / 黄白（Pin 3 / 2） |

> 速率固定 `500 kbit/s`，3-CH CAN Carrier 上不焊 120 Ω 终端电阻（并联接车）。

---

## 四、快速上手

### 1. 离线预览 Web 界面
无需硬件，直接在浏览器打开仓库内的 [web/dashboard_demo.html](web/dashboard_demo.html) 即可体验全部页面与交互。

### 2. 一键编译固件（`WT9932P4C61-TINY` 16 MB）
> **重要**：ESP32-C61 协处理器在 Arduino-ESP32 `3.3.13` 下**必须**附带 `-Wl,--wrap=process_priv_communication` 链接参数，否则会无限重启！完整防变砖步骤与校验命令请看 [AI_DEV_GUIDE.md](AI_DEV_GUIDE.md#1-给-ai-与开发者的强制编译防变砖铁律)。

仓库已提供一键编译并自动做 ELF 防变砖符号校验的 PowerShell 7 脚本：
```powershell
# 自动重建前端内嵌头文件 + 16 MB 编译 + 校验 __wrap_process_priv_communication 符号
pwsh -File tools/compile_wt9932p4c61.ps1
```
如需手动分步执行：
```powershell
# 1. 若修改过前端 web/dashboard_source.html，先重建内嵌头文件与预览页
python tools/build_dashboard.py   # -> src/web/index_html.h (gzip)
python tools/build_demo.py        # -> web/dashboard_demo.html

# 2. 编译 16 MB 双 3 MB OTA 分区固件（sketch 目录名须为 P4-CAN-Universal-v3.35.3）
arduino-cli compile `
  --fqbn "esp32:esp32:esp32p4:ChipVariant=postv3,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=enabled,USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=qio" `
  --build-property "compiler.c.elf.extra_flags=-Wl,--wrap=process_priv_communication" `
  --output-dir build_out `
  "<path-to-P4-CAN-Universal-v3.35.3>"
```

## 目录结构

```text
├── P4-CAN-Universal-v3.35.3.ino  # Arduino 主入口
├── build_opt.h                   # 编译器参数 (-fno-exceptions)
├── README.md / AI_DEV_GUIDE.md   # 使用说明与 AI 协作编译开发指南
├── src/                          # 全部固件源码（按功能域分层，Arduino CLI 自动递归编译）
│   ├── board/                    # 板级引脚、ESP32-C61 兼容补丁、Wi-Fi/BLE/GPIO
│   ├── can/                      # 三路 TWAI 驱动、核心总线调度、错误与 Bus-Off 记录
│   ├── core/                     # 车型锁定、核心状态与主业务逻辑
│   ├── fsd/                      # MPP 0x2F8 限速、R79/DMS、视觉限速、Nag、召唤、踏板
│   ├── comfort/                  # 电池预热、座椅记忆、S3XY 蓝牙按键、遥测与底盘扩展
│   ├── lighting/                 # 灯光引擎、FSD 自动雨刮抑制、急刹双闪、倒车防眩目
│   ├── automatic_shift/          # SmartShift 自动换挡
│   ├── diag/                     # 2 MB PSRAM Wi-Fi 抓包、在线 Diff 表与时序抓包
│   ├── web/                      # HTTP REST API 与内嵌网页数组 (index_html.h)
│   └── p4_tinycrypt/             # BLE 加密库
├── web/                          # 前端源码 (dashboard_source.html)、离线预览与字体图标
├── tools/                        # 一键编译脚本、前端构建工具与 Wi-Fi 远程调试 CLI
├── meta/                         # 上游基线与来源校验元数据
├── third_party/ / vendor/        # 第三方头文件与上游参考快照
└── tests/                        # 主机端单元测试
```

### 3. 连接与 Wi-Fi OTA 升级
- **默认 Wi-Fi 热点**：`P4-CAN-xxxx`（后四位为 MAC 尾号），出厂默认密码 **`12345678`**（强烈建议首次连上后在 **「设置 → 无线网络」** 修改为自定义密码，密码存于 NVS，后续 OTA 不会丢失）。
- **管理界面地址**：`http://192.168.4.1`（纯 AP 不分配默认网关/DNS，手机连接时可保持蜂窝网络上网）。
- **Wi-Fi OTA**：驻车挂 **P 挡**状态下进入「设置 → 固件更新」，上传编译生成的 **`P4-CAN-Universal-v3.35.3.ino.bin`**（**切勿上传 `.merged.bin`，切勿在行车途中 OTA**）。

### 4. PC 端 Wi-Fi 抓包与诊断
```powershell
python tools/p4_wifi_probe.py --host 192.168.4.1 status
python tools/p4_wifi_probe.py --host 192.168.4.1 diff --bus CHASSIS
python tools/p4_wifi_probe.py --host 192.168.4.1 capture --bus CHASSIS --ids 0x2F8,0x238,0x399,0x3FD --duration 20 --out road.csv
python tools/p4_wifi_probe.py --host 192.168.4.1 stream --bus CHASSIS --ids 0x2F8,0x399
```

---

## 五、安全声明与开源协议

- **安全警示**：任何对车载 CAN 总线的写入操作均存在潜在风险（包括但不限于辅助驾驶退出、故障告警、保修影响等）。请务必在安全环境中充分验证，使用 MPP 地图限速修改或各类辅助功能时始终保持对路况的注意力并随时准备接管，过施工/匝道/学校路段请谨慎驾驶。
- **开源致谢**：本项目基于 [P4can-universal-unlock](https://github.com/06066060606060/P4can-universal-unlock) 及社区贡献者成果进行深度裁剪与实车二次开发，遵循 **GNU GPL v3 or later** 协议（详见 [LICENSE](LICENSE)）。仅供个人学习与技术研究使用，风险自负。

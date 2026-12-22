# P4-CAN · 2024 Model Y HW4.0 FSD 专属固件

基于 ESP32-P4 + C6/C5（三路 SN65HVD230 CAN 收发器）的 **2024 款 Tesla Model Y（老款车身 / 实体转向拨杆 / HW4.0 / 已购 FSD）** 专属精简定制固件。

> 完整代码架构、CAN 总线仲裁矩阵、Web API 与二次开发规范请参阅 **[AI_DEV_GUIDE.md](AI_DEV_GUIDE.md)**。

## 定制定位

- **单车型锁定**：移除 Model Y L、Model Y Juniper、Model 3 Highland/Legacy、无拨杆及双线拓扑代码，开机直连三路 CAN（`BODY` / `CHASSIS` / `PARTY`，500 kbit/s），无车型向导。
- **已购 FSD 精简**：彻底删除 EAP 破解、TLSSC 免重启/红绿灯注入、ULC/ALC 变道破解、NOA 自动转向灯、连续 AP、FSD 可视化强开及国家/地图伪装等高风险欺骗功能。
- **保留核心功能**：
  - **FSD 辅助驾驶**：防提醒（Nag Killer Mode H / TSL9）、车内摄像头监控屏蔽（DMS Disable）、视觉限速屏蔽、ISA 限速提醒抑制、AP 加速与回收、智能召唤状态与距离解锁、本次行程踏板响应。
  - **车身与舒适扩展**：电池手动预热与热管理遥测、实体拨杆灯光引擎（远光/雾灯/转向辅助/爆闪）、副驾座椅记忆、SmartShift 自动换挡、底盘扩展（越野/漂移/狂暴/滚轮换挡）、服务模式、S3XY 蓝牙物理按键、首页车体/门盖/BMS 实时状态。
  - **Wi-Fi 远程抓包与在线 Diff**：2 MB PSRAM 环形抓包（131,072 帧、最多 16 ID 过滤）、2048 槽实时 CAN ID 字节变化 Diff 表、`/api/debug/summary` 状态聚合及零依赖 PC CLI `tools/p4_wifi_probe.py`。

## 快速使用

### 1. 离线预览界面
直接在浏览器打开 [dashboard_demo.html](dashboard_demo.html) 即可预览前端面板效果。

### 2. 编译与前端构建
- 前端源码位于 `dashboard_source.html`（修改后需重新生成头文件与预览页）：
  ```powershell
  python tools/build_dashboard.py   # -> index_html.h (gzip)
  python tools/build_demo.py        # -> dashboard_demo.html
  ```
- ESP32-P4 编译 FQBN（Arduino-ESP32 `3.3.12` / `3.3.13`）：
  ```text
  esp32:esp32:esp32p4:ChipVariant=postv3,FlashSize=32M,PartitionScheme=app5M_fat24M_32MB,PSRAM=enabled,USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=qio
  ```

### 3. Wi-Fi 远程调试与 CAN 抓包
板子可通过自带 AP（`192.168.4.1`）或「设置 → Wi-Fi 中继」连入热点/局域网，直接在电脑运行：
```powershell
python tools/p4_wifi_probe.py --host 192.168.4.1 status
python tools/p4_wifi_probe.py --host 192.168.4.1 diff --bus BODY
python tools/p4_wifi_probe.py --host 192.168.4.1 capture --bus CHASSIS --ids 0x3FD,0x399 --duration 15 --out chassis.csv
python tools/p4_wifi_probe.py --host 192.168.4.1 stream --bus CHASSIS --ids 0x3FD
python tools/p4_wifi_probe.py --host 192.168.4.1 dump-all --out ./diag_dump
```

## 默认接线

| 总线 | 控制器 | 默认 TX | 默认 RX |
| :--- | :--- | :--- | :--- |
| CAN 1 `BODY` | TWAI 0 | GPIO4 | GPIO5 |
| CAN 2 `CHASSIS` | TWAI 1 | GPIO26 | GPIO27 |
| CAN 3 `PARTY` | TWAI 2 | GPIO2 | GPIO3 |

## 致谢与协议

本仓库基于 [P4can-universal-unlock](https://github.com/06066060606060/P4can-universal-unlock) 与 AMEN 定制版二次裁剪定制，遵循 **GNU GPL v3 or later**（见 [LICENSE](LICENSE)）。仅供个人学习与实车研究使用，风险自负。

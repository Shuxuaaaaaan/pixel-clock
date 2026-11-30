<div align="center">

# Pixel Clock (AEDL)

基于 WS2812 点阵与 ESP32-S3 的像素时钟门牌工程——包含 3D 打印外壳、ESP32-S3 控制固件、BLE 感知分析工具。

![ESP32-S3](https://img.shields.io/badge/MCU-ESP32--S3--DevKitC--1-E7352C?logo=espressif&logoColor=white)
![PlatformIO](https://img.shields.io/badge/Firmware-PlatformIO%20%2F%20Arduino-FF7F00?logo=platformio&logoColor=white)
![build123d](https://img.shields.io/badge/CAD-build123d-0ea5e9)
![3D Print](https://img.shields.io/badge/3D_Print-Bambu_Lab_P1P-00AE42)
![Python](https://img.shields.io/badge/Tools-Python_3.12-3776AB?logo=python&logoColor=white)
![License](https://img.shields.io/badge/License-MIT-slate)

</div>

---

<div align="center">
  <img src="docs/images/real_door_showcase.jpg" alt="实拍效果" width="540" />
</div>

## 概述

`pixel-clock` 将 3D 打印扩散外壳、ESP32-S3 联网点阵固件与 BLE 存在感知分析工具整合为一套门牌/桌面像素时钟工程，支持挂墙与桌面摆放，提供多阶段轮播、网页控制台与 OTA 无线升级（固件详情见 [`firmware/README.md`](firmware/README.md)）。

## 主要功能

- **5 阶段轮播（支持 180° 旋转显示）**：
  - **`AEDL`（`30s`）**：`6×8` 等宽字体 + 低饱和度宽间距彩虹色轮滚动。
  - **`Welcome To Actual Electronic Design Lab`（`2` 轮）**：8 行比例字体滚动。
  - **时间（`10s`）**：`4×7` 时分 + `3×5` 秒数（底行留空），冒号与秒跳变同步闪烁。
  - **日期（`10s`）**：`4×7` 显示 `MM/DD`。
  - **天气（`10s`）**：Core 0 后台每 15 分钟更新一次西安实时天气（Open-Meteo 主源 + 国内 HTTP 备源），显示 `8×8` 图标与温度。
- **夜间定时与 BLE 无人息屏**：
  - 每天 **`23:00 ~ 10:00`** 自动关闭（可在网页取消）。
  - 其余时段由 BLE 被动扫描控制：每 `60s` 扫描 `4s`（不发扫描请求），依据 `RPA`、`rpa78`（`≥ -78 dBm`）与 `transient_r75` 的 5 分钟滑动均值做双门限判断——检测到人约 `1~2` 分钟点亮，连续无人默认 **`10` 分钟**（网页 `3~60` 分钟可调）自动息屏。
  - 板载 PSRAM 环形缓存最多 `2880` 条（`48h`）分钟级统计，支持网页下载 CSV 或通过 [`software/ble_monitor.py`](software/ble_monitor.py) 拉取并生成 HTML 曲线报告。
- **多 Wi-Fi 管理与网页控制台**：
  - NVS 最多保存 `8` 组 `2.4GHz` Wi-Fi，开机自动连接信号最强网络；无可用网络时开启 `PixelClock-Setup`（`192.168.4.1`）热点配网。
  - 内置网页支持模式切换（轮播 / 时钟 / 弹幕文字 / 像素画板 / 息屏）、亮度与配色调节、`8×32` 在线画板，以及 REST API 与 `ArduinoOTA` 无线更新，详见 [`firmware/README.md`](firmware/README.md)。

## 显示效果预览

![轮播效果预览](hardware/renders/05_carousel_preview.png)

## 3D 打印外壳与结构

外壳使用 `build123d` 参数化设计，整机主体厚度 `13.4 mm`，适配 **Bambu Lab P1P (`256×256×256 mm`)** 热床沿 45° 副对角线免支撑一体成型打印，兼容 `10 mm` 灯珠间距的 `8×32` 柔性 WS2812 软板。

![多角度装配与爆炸视图](hardware/renders/01_assembled_multi_angle.png)

![真实STL剖面与风道检查](hardware/renders/02_cross_section_details.png)

| 打印件 (`hardware/stl/`) | 用途 | 包围盒 (`mm`) | 打印说明 |
| :--- | :--- | :--- | :--- |
| `pixel_clock_front_body_p1p_ready.stl` | 主壳体（`0.6 mm` 面板 + `8×32` 格栅） | `248.2 × 248.2 × 93.2` | 45° 对角线侧立免支撑，自带鼠耳 |
| `pixel_clock_back_cover_p1p_ready.stl` | 散热后盖（双葫芦孔 + 燕尾滑轨） | `240.2 × 240.2 × 87.6` | 45° 对角线侧立免支撑，带 5 组可掰除底座 |
| `pixel_clock_controller_backpack_body.stl` | 控制盒小书包（内腔 `67.6×45.6×13.9`） | `72.0 × 50.0 × 18.5` | 平放免支撑，兼作桌面底座 |
| `pixel_clock_controller_backpack_lid.stl` | 控制盒散热盖 | `67.1 × 46.4 × 3.4` | 平放免支撑 |

> 切片请勿使用带 `_ref_` 前缀的装配参考 STL。结构尺寸、风道与滑轨接口规格见 [`docs/mechanical_design.md`](docs/mechanical_design.md)。

<details>
<summary>P1P 切片参数、排盘图与组装步骤</summary>

![P1P 热床排盘校验](hardware/renders/03_p1p_bed_layout.png)

![局部细节特写](hardware/renders/04_key_details_closeup.png)

- **耗材与切片**：白色 / 哑光白 PLA（`0.6 mm` 前面板透光用）；`0.4 mm` 喷嘴、`0.16 mm` 层高、Arachne 墙生成器、**关闭支撑**、关闭/调低辅助风扇。导入 `*_p1p_ready.stl` 后不要自动旋转或加 Brim。
- **组装**：剪除主壳体防翘鼠耳，掰除后盖底部 5 组防晃支脚；软板焊点朝下装入凹槽，3Pin 线由后盖中下部出线孔（`X=0, Z=18 mm`）穿出后卡扣合盖。

</details>

## 硬件接线

| ESP32-S3 (`DevKitC-1 N16R8`) | `8×32` WS2812 软板 | 说明 |
| :--- | :--- | :--- |
| **`GPIO14`** | `DIN` | 建议串接 `220~470 Ω` 电阻 |
| `5V` | `5V` | 建议 `5V 2A` 供电；固件限流 `MAX_POWER_MA = 1200 mA` |
| `GND` | `GND` | 共地 |

## 快速开始

```powershell
git clone https://github.com/Shuxuaaaaaan/pixel-clock.git
cd pixel-clock
```

如需在首次烧录前预置 Wi-Fi，可复制模板生成本地配置（`secrets.h` 已加入 `.gitignore`）：

```powershell
Copy-Item firmware/include/secrets.example.h firmware/include/secrets.h
```

编译与烧录（PlatformIO）：

```powershell
cd firmware
pio run -t upload
# 局域网 OTA 升级
pio run -t upload --upload-port pixelclock.local
```

BLE 环境数据拉取与分析（可选，仅依赖 Python 3 标准库）：

```powershell
python software/ble_monitor.py --host <CLOCK_IP> status
python software/ble_monitor.py --host <CLOCK_IP> pull
python software/ble_monitor.py --host <CLOCK_IP> analyze
```

## 目录结构

```text
pixel_clock/
├── README.md
├── docs/
│   ├── mechanical_design.md             # 机械结构与接口说明
│   └── images/                          # 门牌实拍图
├── hardware/
│   ├── cad/                             # build123d 参数化建模与渲染脚本
│   ├── stl/                             # STL 打印文件
│   ├── step/                            # STEP 工程文件
│   └── renders/                         # 效果预览与结构渲染图
├── firmware/
│   ├── platformio.ini                   # ESP32-S3 PlatformIO 配置
│   ├── include/                         # 显示、BLE 监测、Web UI 与 secrets.example.h
│   └── src/                             # 主控逻辑、渲染与 BLE 状态机
├── software/
│   ├── ble_monitor.py                   # BLE 查询、CSV 拉取与 HTML 分析脚本
│   └── README.md
└── assets/
    └── preview_carousel.py              # 5 阶段轮播效果预览脚本
```

## 许可证

本项目代码与 3D 结构设计采用 **MIT License**。

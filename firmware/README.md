# Pixel Clock Firmware (ESP32-S3)

已适配 **ESP32-S3-DevKitC-1 (N16R8)** + **`8×32` 柔性 WS2812 点阵**，支持 5 阶段默认轮播、西安实时天气、夜间定时自动关闭、多 Wi-Fi 自动选优、Captive Portal 配网热点、网页控制台、REST API 与 OTA 无线升级。

---

## 硬件连接 (`GPIO14`)

- `DIN` ──> **`GPIO14`**（建议串接 `220~470 Ω` 电阻）
- `5V` ──> `5V`（软件硬限制总 LED 电流上限 **`1200 mA`**，配合 `5V 2A` 电源留足安全裕量）
- `GND` ──> `GND`

---

## 默认 5 阶段轮播逻辑（支持旋转 180°）

1. **`AEDL` 大字（`30s`）**：`6×8` 加粗等宽大字 + 低饱和度宽间距彩虹色轮滚动（同屏 ≤3 种邻近色）。
2. **`Welcome To Actual Electronic Design Lab`（`2` 轮）**：8 行高大小写比例像素字慢速滚动 + 低饱和度宽间距彩虹色轮。
3. **时间（`10s`）**：`4×7` 硬朗等宽时分 + `3×5` 小字秒（底留空 1 行，与秒跳变锁相的闪烁冒号）。
4. **日期（`10s`）**：`4×7` 显示 `MM/DD`（底留空 1 行）。
5. **西安天气（`10s`）**：后台 Core 0 异步抓取西安实时天气（Open-Meteo 主源 + 国内 HTTP 备源，每 15 分钟自动刷新），左侧显示 `8×8` 彩色天气图标，右侧显示实时温度 `°C`。

- **夜间自动关闭**：每天 **`23:00 ~ 10:00`** 强制关闭 LED 点阵显示，网页可开启/关闭。
- **BLE 无人自动息屏（存在感知）**：在非夜间关闭时段内，每分钟被动扫描蓝牙环境并做 5 分钟滑动平均 + 施密特双门限判断；有人活跃时 `1~2` 分钟内自动点亮，连续无人默认 **`10` 分钟**（网页可调 `3~60` 分钟）自动息屏，防止空房间空播。

---

## RESTful HTTP API（供后续软件/脚本远程控制）

- **`GET /api/status`**：读取 Wi-Fi、IP、RSSI、时间、NTP、西安天气、夜间关闭状态与全部配置。
- **`POST /api/config`**：更新模式（`0=仅时钟, 1=文字, 2=画板, 3=息屏, 4=轮播`）、`rotate180`、亮度、`nightOff` 与配色并保存 NVS。
- **`POST /api/frame`**：推送 `8×32` 整帧 RGB 数组（`256` 个 `0xRRGGBB` 整数）。
- **多 Wi-Fi 管理**：`GET /api/wifi/list`、`GET /api/wifi/scan`、`POST /api/wifi/add`、`POST /api/wifi/delete`、`POST /api/wifi/connect`。
- **BLE 24h 环境监测**：`GET /api/ble/status`、`GET /api/ble/devices`、`GET /api/ble/history.csv`（每分钟被动扫描 4s，PSRAM 缓存最多 48h 样本，不影响展示）。

---

## 编译与烧录

首次编译前如需要预置默认 Wi-Fi，可复制 `include/secrets.example.h` 为 `include/secrets.h`（已在 `.gitignore` 中排除）；也可留空，上电后自动开启配网热点 `PixelClock-Setup`。

```powershell
# USB 串口烧录（自动探测端口，或加 --upload-port COMx）
pio run -t upload

# 局域网 OTA 无线升级
pio run -t upload --upload-port pixelclock.local
```

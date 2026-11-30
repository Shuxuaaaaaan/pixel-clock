# Companion Software Tools

## `ble_monitor.py` — 24h 蓝牙环境监测与特征分析工具

配合 ESP32-S3 时钟固件内置的被动 BLE 采集（每分钟扫描 `4s`，时钟本地缓存最多 `48h / 2880` 条样本，不干扰展示与夜间熄屏）：

```powershell
# 查看当前蓝牙采样与周边设备明细
python software/ble_monitor.py --host <CLOCK_IP> status

# 拉取时钟缓存的全量 24h/48h CSV（保存至 software/data/，已加入 .gitignore）
python software/ble_monitor.py --host <CLOCK_IP> pull

# 持续每 60s 在电脑本地同步追加备份 CSV（可选）
python software/ble_monitor.py --host <CLOCK_IP> watch

# 分析收集到的 CSV，输出分时段统计表并生成交互式 HTML 曲线报告
python software/ble_monitor.py --host <CLOCK_IP> analyze
```

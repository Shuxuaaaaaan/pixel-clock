#!/usr/bin/env python3
"""
ESP32-S3 Pixel Clock 24h BLE Environment Monitor & Analyzer.

Usage:
  python ble_monitor.py status                     # Print latest BLE summary & nearby devices
  python ble_monitor.py pull                       # Download full 24h/48h CSV from clock
  python ble_monitor.py watch                      # Poll & append samples every 60s locally
  python ble_monitor.py analyze [csv_path]         # Summarize 24h curves & generate HTML chart
"""

import argparse
import csv
import datetime as dt
import html
import json
import statistics
import sys
import time
import urllib.request
from pathlib import Path

DEFAULT_HOST = "pixelclock.local"
DATA_DIR = Path(__file__).resolve().parent / "data"

COMPANY_NAMES = {
    0x004C: "Apple",
    0x0006: "Microsoft",
    0x0075: "Samsung",
    0x00E0: "Google",
    0x038F: "Xiaomi",
    0x027D: "Huawei",
    0x0157: "Anhui Huami",
    0x0059: "Nordic",
    0x02E5: "Espressif",
}

CSV_HEADER = [
    "time",
    "epoch",
    "uptime_sec",
    "total",
    "r65",
    "r75",
    "r85",
    "pub",
    "static_rand",
    "rpa",
    "apple",
    "persistent",
    "transient",
    "transient_r75",
    "rpa78",
    "occupied",
    "max_rssi",
]


def http_get_text(url: str, timeout: float = 8.0) -> str:
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    with opener.open(url, timeout=timeout) as resp:
        return resp.read().decode("utf-8", errors="replace")


def http_get_json(url: str, timeout: float = 8.0) -> dict:
    return json.loads(http_get_text(url, timeout=timeout))


def fmt_company(cid: int) -> str:
    if cid < 0 or cid == 0xFFFF:
        return "-"
    name = COMPANY_NAMES.get(cid)
    return f"{name}(0x{cid:04X})" if name else f"0x{cid:04X}"


def cmd_status(host: str) -> None:
    st = http_get_json(f"http://{host}/api/ble/status")
    devs = http_get_json(f"http://{host}/api/ble/devices")

    print(f"Clock BLE Monitor @ {host}")
    print(
        f"  ready={st.get('ready')} scanning={st.get('scanning')} "
        f"samples={st.get('sample_count')}/{st.get('capacity')} "
        f"(interval={st.get('interval_sec')}s, window={st.get('duration_sec')}s)"
    )
    if "occupied" in st:
        print(
            f"  presence: occupied={st.get('occupied')} "
            f"quiet={st.get('quiet_minutes')}/{st.get('hold_minutes')}m | "
            f"5mMA: rpa={st.get('rpa_ma5')} rpa78={st.get('rpa78_ma5')} "
            f"tr75={st.get('tr75_ma5')} r75={st.get('r75_ma5')}"
        )
    print(
        f"  memory: free_heap={st.get('free_heap')} B, "
        f"min_free_heap={st.get('min_free_heap')} B, "
        f"psram_free={st.get('free_psram')}/{st.get('psram_size')} B"
    )
    latest = st.get("latest")
    if latest:
        print(
            f"  latest [{latest.get('time')}]: total={latest.get('total')} "
            f"r65={latest.get('r65')} r75={latest.get('r75')} r85={latest.get('r85')} | "
            f"rpa={latest.get('rpa')} pub={latest.get('pub')} stat={latest.get('static_rand')} "
            f"apple={latest.get('apple')} | persist={latest.get('persistent')} "
            f"transient={latest.get('transient')} transient_r75={latest.get('transient_r75')} "
            f"max_rssi={latest.get('max_rssi')} dBm"
        )
    print("\nNearby devices in last 4s passive scan:")
    print(f"  {'MAC':<18} {'TYPE':<5} {'RSSI':>5} {'VENDOR':<18} {'AGE(s)':>7} {'CNT':>4} {'PERSIST':<7} NAME")
    for d in devs.get("devices", []):
        print(
            f"  {d['mac']:<18} {d['type']:<5} {d['rssi']:>5} "
            f"{fmt_company(d.get('company_id', -1)):<18} {d['age_sec']:>7} "
            f"{d['seen_count']:>4} {'YES' if d['persistent'] else 'no':<7} {d.get('name', '')}"
        )


def cmd_pull(host: str, output: str | None) -> Path:
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    csv_text = http_get_text(f"http://{host}/api/ble/history.csv", timeout=20.0)
    lines = [ln for ln in csv_text.splitlines() if ln.strip()]
    sample_rows = max(0, len(lines) - 1)

    latest_path = DATA_DIR / "ble_history_latest.csv"
    latest_path.write_text(csv_text, encoding="utf-8")

    if output:
        out_path = Path(output)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(csv_text, encoding="utf-8")
    else:
        ts = dt.datetime.now().strftime("%Y%m%d_%H%M%S")
        out_path = DATA_DIR / f"ble_history_{ts}.csv"
        out_path.write_text(csv_text, encoding="utf-8")

    print(f"Pulled {sample_rows} samples -> {out_path} (and updated {latest_path})")
    return out_path


def cmd_watch(host: str, interval: int, output: str | None) -> None:
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    out_path = Path(output) if output else (DATA_DIR / "ble_watch.csv")
    out_path.parent.mkdir(parents=True, exist_ok=True)

    seen_epochs: set[tuple[int, int]] = set()
    if out_path.exists():
        with out_path.open("r", encoding="utf-8", newline="") as f:
            reader = csv.DictReader(f)
            for row in reader:
                try:
                    seen_epochs.add((int(row["epoch"]), int(row["uptime_sec"])))
                except (KeyError, ValueError):
                    pass
    else:
        with out_path.open("w", encoding="utf-8", newline="") as f:
            csv.writer(f).writerow(CSV_HEADER)

    print(f"Watching http://{host}/api/ble/status every {interval}s -> {out_path}")
    print("Press Ctrl+C to stop.")
    while True:
        try:
            st = http_get_json(f"http://{host}/api/ble/status")
            lt = st.get("latest")
            if lt:
                key = (int(lt.get("epoch", 0)), int(lt.get("uptime_sec", 0)))
                if key not in seen_epochs:
                    seen_epochs.add(key)
                    row = [lt.get(col, "") for col in CSV_HEADER]
                    with out_path.open("a", encoding="utf-8", newline="") as f:
                        csv.writer(f).writerow(row)
                    print(
                        f"[{lt.get('time')}] total={lt.get('total'):>2} "
                        f"r75={lt.get('r75'):>2} transient_r75={lt.get('transient_r75'):>2} "
                        f"persist={lt.get('persistent'):>2} rpa={lt.get('rpa'):>2} "
                        f"apple={lt.get('apple'):>2} max_rssi={lt.get('max_rssi')} "
                        f"(buf={st.get('sample_count')}/{st.get('capacity')})"
                    )
        except Exception as exc:
            print(f"[{dt.datetime.now():%H:%M:%S}] poll warning: {exc}", file=sys.stderr)
        time.sleep(interval)


def load_csv_rows(csv_path: Path) -> list[dict]:
    rows = []
    with csv_path.open("r", encoding="utf-8", newline="") as f:
        reader = csv.DictReader(f)
        for r in reader:
            if not r.get("time") or r["time"] == "unsynced":
                continue
            try:
                t_obj = dt.datetime.strptime(r["time"], "%Y-%m-%d %H:%M:%S")
            except ValueError:
                continue
            parsed = {"_dt": t_obj, "time": r["time"]}
            for col in CSV_HEADER[1:]:
                parsed[col] = int(r[col]) if (col in r and r[col] != "") else 0
            rows.append(parsed)
    return rows


def percentile(vals: list[int], q: float) -> float:
    if not vals:
        return 0.0
    s = sorted(vals)
    idx = min(len(s) - 1, max(0, int(round((len(s) - 1) * q))))
    return float(s[idx])


def render_html_report(rows: list[dict], out_html: Path, src_name: str) -> None:
    labels = [r["time"][5:16] for r in rows]
    series_defs = [
        ("total", "总设备数 (total)", "#94a3b8"),
        ("r85", "远场 >=-85dBm (r85)", "#64748b"),
        ("r75", "房间 >=-75dBm (r75)", "#38bdf8"),
        ("r65", "近场 >=-65dBm (r65)", "#0284c7"),
        ("rpa", "手机/手表动态RPA (rpa)", "#a78bfa"),
        ("rpa78", "近场个人RPA >=-78dBm (rpa78)", "#10b981"),
        ("apple", "Apple设备 (apple)", "#f472b6"),
        ("persistent", "固定常驻>=30m (persistent)", "#f59e0b"),
        ("transient_r75", "近场非固定活跃 (transient_r75)", "#22c55e"),
        ("occupied", "判定有人状态 (occupied*10)", "#ef4444"),
    ]
    payload = {
        "labels": labels,
        "series": [
            {
                "key": k,
                "name": label,
                "color": col,
                "data": [r[k] * 10 if k == "occupied" else r[k] for r in rows],
            }
            for k, label, col in series_defs
        ],
    }

    html_doc = f"""<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8" />
<title>BLE 24h 环境监测特征报告</title>
<style>
  body {{ font-family: system-ui, sans-serif; background:#0f172a; color:#e2e8f0; margin:0; padding:20px; }}
  h1 {{ font-size:20px; margin:0 0 8px; }}
  .meta {{ color:#94a3b8; font-size:13px; margin-bottom:14px; }}
  .card {{ background:#1e293b; border-radius:12px; padding:16px; margin-bottom:16px; }}
  .toggles {{ display:flex; flex-wrap:wrap; gap:10px; margin-bottom:12px; font-size:13px; }}
  label {{ display:inline-flex; align-items:center; gap:5px; cursor:pointer; background:#0f172a; padding:5px 9px; border-radius:8px; }}
  canvas {{ width:100%; height:440px; background:#0b1220; border-radius:8px; display:block; }}
  #hoverInfo {{ font-size:12px; color:#cbd5e1; margin-top:8px; min-height:18px; }}
</style>
</head>
<body>
  <h1>Pixel Clock 24h 蓝牙环境监测曲线 ({html.escape(src_name)})</h1>
  <div class="meta">样本数: {len(rows)} | 起止时间: {html.escape(rows[0]['time'])} ~ {html.escape(rows[-1]['time'])}</div>
  <div class="card">
    <div class="toggles" id="toggles"></div>
    <canvas id="chart" width="1400" height="440"></canvas>
    <div id="hoverInfo">移动鼠标查看任意时刻明细数值</div>
  </div>
<script>
const DATA = {json.dumps(payload, ensure_ascii=False)};
const enabled = new Set(['total', 'r75', 'persistent', 'transient_r75', 'rpa']);
const togBox = document.getElementById('toggles');
DATA.series.forEach(s => {{
  const lbl = document.createElement('label');
  const cb = document.createElement('input');
  cb.type = 'checkbox';
  cb.checked = enabled.has(s.key);
  cb.onchange = () => {{
    if (cb.checked) enabled.add(s.key); else enabled.delete(s.key);
    draw();
  }};
  const sw = document.createElement('span');
  sw.style.cssText = `display:inline-block;width:10px;height:10px;border-radius:2px;background:${{s.color}}`;
  lbl.appendChild(cb);
  lbl.appendChild(sw);
  lbl.appendChild(document.createTextNode(s.name));
  togBox.appendChild(lbl);
}});

const canvas = document.getElementById('chart');
const ctx = canvas.getContext('2d');
let hoverIdx = -1;

function draw() {{
  const W = canvas.width, H = canvas.height;
  const pad = {{l:48, r:16, t:20, b:36}};
  const pw = W - pad.l - pad.r, ph = H - pad.t - pad.b;
  ctx.clearRect(0, 0, W, H);
  const n = DATA.labels.length;
  if (n < 1) return;

  let maxVal = 5;
  DATA.series.forEach(s => {{
    if (!enabled.has(s.key)) return;
    s.data.forEach(v => {{ if (v > maxVal) maxVal = v; }});
  }});
  maxVal = Math.ceil(maxVal * 1.15);

  ctx.strokeStyle = '#1e293b';
  ctx.lineWidth = 1;
  ctx.font = '12px monospace';
  ctx.fillStyle = '#94a3b8';
  for (let g = 0; g <= 5; g++) {{
    const y = pad.t + ph * (1 - g / 5);
    ctx.beginPath(); ctx.moveTo(pad.l, y); ctx.lineTo(W - pad.r, y); ctx.stroke();
    ctx.fillText(Math.round(maxVal * g / 5), 6, y + 4);
  }}

  const step = Math.max(1, Math.floor(n / 10));
  for (let i = 0; i < n; i += step) {{
    const x = pad.l + (n === 1 ? 0 : (i / (n - 1)) * pw);
    ctx.beginPath(); ctx.moveTo(x, pad.t); ctx.lineTo(x, pad.t + ph); ctx.stroke();
    ctx.fillText(DATA.labels[i], Math.max(pad.l, x - 34), H - 10);
  }}

  DATA.series.forEach(s => {{
    if (!enabled.has(s.key)) return;
    ctx.strokeStyle = s.color;
    ctx.lineWidth = 2;
    ctx.beginPath();
    for (let i = 0; i < n; i++) {{
      const x = pad.l + (n === 1 ? 0 : (i / (n - 1)) * pw);
      const y = pad.t + ph * (1 - s.data[i] / maxVal);
      if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
    }}
    ctx.stroke();
  }});

  if (hoverIdx >= 0 && hoverIdx < n) {{
    const x = pad.l + (n === 1 ? 0 : (hoverIdx / (n - 1)) * pw);
    ctx.strokeStyle = '#e2e8f0';
    ctx.lineWidth = 1;
    ctx.beginPath(); ctx.moveTo(x, pad.t); ctx.lineTo(x, pad.t + ph); ctx.stroke();
  }}
}}

canvas.onmousemove = (e) => {{
  const rect = canvas.getBoundingClientRect();
  const scaleX = canvas.width / rect.width;
  const x = (e.clientX - rect.left) * scaleX;
  const padL = 48, padR = 16, pw = canvas.width - padL - padR;
  const n = DATA.labels.length;
  if (n < 1) return;
  const ratio = Math.min(1, Math.max(0, (x - padL) / pw));
  hoverIdx = Math.round(ratio * (n - 1));
  const parts = DATA.series
    .filter(s => enabled.has(s.key))
    .map(s => `${{s.key}}=${{s.data[hoverIdx]}}`);
  document.getElementById('hoverInfo').innerText =
    `[${{DATA.labels[hoverIdx]}}]  ` + parts.join(' | ');
  draw();
}};
draw();
</script>
</body>
</html>
"""
    out_html.write_text(html_doc, encoding="utf-8")


def cmd_analyze(host: str, csv_arg: str | None, html_out: str | None) -> None:
    if csv_arg:
        csv_path = Path(csv_arg)
    else:
        latest_path = DATA_DIR / "ble_history_latest.csv"
        if latest_path.exists():
            csv_path = latest_path
        else:
            csv_path = cmd_pull(host, None)

    rows = load_csv_rows(csv_path)
    if not rows:
        print(f"No valid NTP-synced rows in {csv_path}")
        return

    print(f"Loaded {len(rows)} samples from {csv_path}")
    print(f"Time span: {rows[0]['time']} -> {rows[-1]['time']}\n")

    by_hour: dict[int, list[dict]] = {h: [] for h in range(24)}
    for r in rows:
        by_hour[r["_dt"].hour].append(r)

    print("Hourly Summary (mean values; transient_r75 / r75 include min..max):")
    print(
        f"  {'HOUR':<6} {'N':>4} {'total':>7} {'r65':>6} {'r75(min..max)':>15} "
        f"{'r85':>6} {'persist':>7} {'trans_r75(min..max)':>20} {'rpa':>6} {'apple':>6}"
    )
    for h in range(24):
        hrs = by_hour[h]
        if not hrs:
            continue
        t_avg = statistics.mean(x["total"] for x in hrs)
        r65_avg = statistics.mean(x["r65"] for x in hrs)
        r75_vals = [x["r75"] for x in hrs]
        r85_avg = statistics.mean(x["r85"] for x in hrs)
        per_avg = statistics.mean(x["persistent"] for x in hrs)
        tr_vals = [x["transient_r75"] for x in hrs]
        rpa_avg = statistics.mean(x["rpa"] for x in hrs)
        app_avg = statistics.mean(x["apple"] for x in hrs)
        print(
            f"  {h:02d}:00  {len(hrs):>4} {t_avg:>7.1f} {r65_avg:>6.1f} "
            f"{statistics.mean(r75_vals):>5.1f}({min(r75_vals):>2}..{max(r75_vals):>2})  "
            f"{r85_avg:>6.1f} {per_avg:>7.1f} "
            f"{statistics.mean(tr_vals):>5.1f}({min(tr_vals):>2}..{max(tr_vals):>2})       "
            f"{rpa_avg:>6.1f} {app_avg:>6.1f}"
        )

    night = [r for r in rows if 2 <= r["_dt"].hour < 6]
    day = [r for r in rows if 10 <= r["_dt"].hour < 22]
    if night and day:
        print("\nNight Baseline (02:00~06:00) vs Daytime (10:00~22:00) Comparison:")
        for key in ["total", "r65", "r75", "r85", "persistent", "transient", "transient_r75", "rpa", "apple"]:
            nv = [r[key] for r in night]
            dv = [r[key] for r in day]
            n_mean = statistics.mean(nv)
            n_p90 = percentile(nv, 0.90)
            d_mean = statistics.mean(dv)
            d_p90 = percentile(dv, 0.90)
            ratio = (d_mean / n_mean) if n_mean > 0.05 else float("inf")
            print(
                f"  {key:<14}: night_mean={n_mean:5.2f} (p90={n_p90:4.1f}) | "
                f"day_mean={d_mean:5.2f} (p90={d_p90:4.1f}) | day/night={ratio:5.2f}x"
            )

    report_path = Path(html_out) if html_out else (csv_path.parent / "ble_report.html")
    render_html_report(rows, report_path, csv_path.name)
    print(f"\nInteractive HTML chart saved -> {report_path}")


def main() -> None:
    parser = argparse.ArgumentParser(description="Pixel Clock 24h BLE monitor & analyzer")
    parser.add_argument("--host", default=DEFAULT_HOST, help="Clock hostname or LAN IP (default: pixelclock.local)")
    sub = parser.add_subparsers(dest="cmd", required=True)

    sub.add_parser("status", help="Show latest BLE status and nearby devices")

    p_pull = sub.add_parser("pull", help="Pull full BLE history CSV from clock")
    p_pull.add_argument("-o", "--output", help="Output CSV path")

    p_watch = sub.add_parser("watch", help="Poll clock every N seconds and append to local CSV")
    p_watch.add_argument("--interval", type=int, default=60, help="Poll interval seconds (default: 60)")
    p_watch.add_argument("-o", "--output", help="Local watch CSV path")

    p_ana = sub.add_parser("analyze", help="Analyze BLE CSV and render HTML report")
    p_ana.add_argument("csv_path", nargs="?", help="Input CSV (defaults to data/ble_history_latest.csv or pulls)")
    p_ana.add_argument("--html", help="Output HTML report path")

    args = parser.parse_args()
    if args.cmd == "status":
        cmd_status(args.host)
    elif args.cmd == "pull":
        cmd_pull(args.host, args.output)
    elif args.cmd == "watch":
        cmd_watch(args.host, args.interval, args.output)
    elif args.cmd == "analyze":
        cmd_analyze(args.host, args.csv_path, args.html)


if __name__ == "__main__":
    main()

#pragma once

#include <pgmspace.h>

const char WEB_UI_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="UTF-8" />
<meta name="viewport" content="width=device-width,initial-scale=1" />
<title>8x32 像素时钟控制台</title>
<style>
  :root {
    --bg: #0f172a; --card: #1e293b; --border: #334155;
    --text: #f1f5f9; --muted: #94a3b8; --accent: #38bdf8;
  }
  * { box-sizing: border-box; }
  body {
    margin: 0; padding: 16px; font-family: system-ui, -apple-system, sans-serif;
    background: var(--bg); color: var(--text); max-width: 760px; margin-inline: auto;
  }
  h1 { font-size: 1.25rem; margin: 0 0 12px; display: flex; align-items: center; justify-content: space-between; gap: 8px; flex-wrap: wrap; }
  .badge { font-size: 0.78rem; padding: 3px 9px; border-radius: 999px; background: #0c4a6e; color: var(--accent); }
  .card {
    background: var(--card); border: 1px solid var(--border); border-radius: 12px;
    padding: 14px; margin-bottom: 14px;
  }
  .card h2 { font-size: 0.95rem; margin: 0 0 10px; color: var(--accent); }
  .row { display: flex; gap: 10px; flex-wrap: wrap; align-items: center; margin-bottom: 10px; }
  label { font-size: 0.85rem; color: var(--muted); }
  input[type=text], input[type=password] {
    background: #0f172a; color: var(--text); border: 1px solid var(--border);
    border-radius: 8px; padding: 8px 10px; font-size: 0.9rem; flex: 1; min-width: 140px;
  }
  input[type=color] { width: 42px; height: 34px; border: none; background: transparent; cursor: pointer; }
  input[type=range] { flex: 1; min-width: 140px; }
  button {
    background: #0284c7; color: #fff; border: none; border-radius: 8px;
    padding: 8px 13px; font-size: 0.86rem; cursor: pointer; font-weight: 600;
  }
  button.sec { background: #334155; }
  button.active { background: #059669; }
  button.del { background: #7f1d1d; padding: 5px 10px; font-size: 0.78rem; }
  .grid-wrap { overflow-x: auto; padding-bottom: 6px; }
  .pixel-grid {
    display: grid; grid-template-columns: repeat(32, 18px); grid-template-rows: repeat(8, 18px);
    gap: 2px; background: #020617; padding: 6px; border-radius: 8px; width: max-content;
    user-select: none; touch-action: none;
  }
  .px { width: 18px; height: 18px; border-radius: 3px; background: #1e293b; cursor: crosshair; }
  .status { font-size: 0.82rem; color: var(--muted); line-height: 1.5; }
  .wifi-list { display: flex; flex-direction: column; gap: 6px; margin-bottom: 10px; }
  .wifi-item {
    display: flex; align-items: center; justify-content: space-between; gap: 8px;
    background: #0f172a; border: 1px solid var(--border); border-radius: 8px; padding: 7px 10px;
    font-size: 0.86rem;
  }
  .scan-pills { display: flex; flex-wrap: wrap; gap: 6px; margin-bottom: 10px; }
  .pill {
    background: #0f172a; border: 1px solid var(--border); color: var(--text);
    border-radius: 999px; padding: 4px 10px; font-size: 0.78rem; cursor: pointer;
  }
  .pill:hover { border-color: var(--accent); color: var(--accent); }
  .toast { position: fixed; bottom: 16px; right: 16px; background: #059669; color: #fff;
           padding: 8px 14px; border-radius: 8px; font-size: 0.85rem; opacity: 0; transition: opacity .2s; pointer-events: none; }
  .toast.show { opacity: 1; }
</style>
</head>
<body>
  <h1>
    <span>8×32 AEDL Pixel Clock</span>
    <span class="badge" id="netBadge">连接中...</span>
  </h1>

  <div class="card">
    <h2>设备状态 &amp; 显示模式</h2>
    <div class="status" id="statusLine">正在加载设备信息...</div>
    <div class="row" style="margin-top:10px;">
      <button id="m4" onclick="setMode(4)">轮播模式</button>
      <button id="m0" onclick="setMode(0)">仅时钟</button>
      <button id="m1" onclick="setMode(1)">文字/弹幕</button>
      <button id="m2" onclick="setMode(2)">像素画板</button>
      <button id="m3" class="sec" onclick="setMode(3)">息屏待机</button>
    </div>
    <div class="row">
      <label>显示亮度 (<span id="briVal">28</span>/120)</label>
      <input type="range" id="brightness" min="1" max="120" value="28"
             oninput="document.getElementById('briVal').innerText=this.value"
             onchange="saveConfig()" />
    </div>
    <div class="row">
      <label><input type="checkbox" id="nightOff" checked onchange="saveConfig()" /> 夜间强制关闭 (23:00~10:00)</label>
      <label><input type="checkbox" id="bleAuto" checked onchange="saveConfig()" /> BLE 无人自动息屏</label>
      <label>无人延时 (<span id="holdVal">10</span>分)</label>
      <input type="range" id="bleHoldMin" min="3" max="60" value="10" style="width:110px"
             oninput="document.getElementById('holdVal').innerText=this.value"
             onchange="saveConfig()" />
    </div>
  </div>

  <div class="card">
    <h2>显示与时钟设置</h2>
    <div class="row">
      <label><input type="checkbox" id="rotate180" checked onchange="saveConfig()" /> 旋转 180°</label>
      <label><input type="checkbox" id="use24h" checked onchange="saveConfig()" /> 24小时制</label>
      <label><input type="checkbox" id="showSec" checked onchange="saveConfig()" /> 显示秒 (大字+小秒)</label>
      <label><input type="checkbox" id="blinkCol" checked onchange="saveConfig()" /> 冒号闪烁</label>
    </div>
    <div class="row">
      <label>数字颜色</label><input type="color" id="clockColor" value="#fafafa" onchange="saveConfig()" />
      <label>冒号/斜杠/秒颜色</label><input type="color" id="colonColor" value="#008cff" onchange="saveConfig()" />
      <label>底光颜色</label><input type="color" id="bgColor" value="#ffffff" onchange="saveConfig()" />
    </div>
    <div class="row">
      <label>防串光背景微光 (<span id="bgVal">0</span>/10，0=关闭)</label>
      <input type="range" id="bgGlow" min="0" max="10" value="0"
             oninput="document.getElementById('bgVal').innerText=this.value"
             onchange="saveConfig()" />
    </div>
  </div>

  <div class="card">
    <h2>网络推送文字 / 跑马灯</h2>
    <div class="row">
      <input type="text" id="customText" maxlength="80" placeholder="输入英文/数字/符号 (<=6字居中，更长自动滚动)" />
      <input type="color" id="textColor" value="#38bdf8" />
    </div>
    <div class="row">
      <label>滚动速度 (<span id="spdVal">60</span> ms)</label>
      <input type="range" id="scrollSpeed" min="30" max="200" value="60"
             oninput="document.getElementById('spdVal').innerText=this.value" />
      <button onclick="sendText()">立即显示文字</button>
    </div>
  </div>

  <div class="card">
    <h2>8×32 远程像素画板 (支持鼠标拖拽绘制)</h2>
    <div class="row">
      <label>画笔颜色</label><input type="color" id="brushColor" value="#ff9f1c" />
      <button class="sec" onclick="clearCanvas()">清空画板</button>
      <button onclick="pushCanvas()">发送到灯板</button>
    </div>
    <div class="grid-wrap"><div class="pixel-grid" id="grid"></div></div>
  </div>

  <div class="card">
    <h2>多 Wi-Fi 自动配置（最多保存 8 个 2.4GHz 网络）</h2>
    <div class="wifi-list" id="wifiList"></div>
    <div class="row">
      <button class="sec" onclick="scanWifi()">扫描附近 2.4G Wi-Fi</button>
      <button class="sec" onclick="reconnectBest()">立即重扫并连接最佳网络</button>
    </div>
    <div class="scan-pills" id="scanResults"></div>
    <div class="row">
      <input type="text" id="wifiSsid" placeholder="点击上方扫描结果或手动输入 SSID" />
      <input type="password" id="wifiPass" placeholder="Wi-Fi 密码（开放网络可留空）" />
    </div>
    <div class="row">
      <button class="sec" onclick="addWifi(false)">仅保存到列表</button>
      <button onclick="addWifi(true)">保存并立即连接</button>
    </div>
  </div>

  <div class="card">
    <h2>蓝牙环境监测（24h 被动采集 · 仅供数据分析）</h2>
    <div class="status" id="bleStatusLine">蓝牙监测初始化中...</div>
    <div class="row">
      <a href="/api/ble/history.csv" download="ble_history.csv"><button type="button">下载 24h CSV</button></a>
      <button type="button" class="sec" onclick="fetchBleDevices()">查看当前周边设备</button>
    </div>
    <div class="wifi-list" id="bleDevList" style="display:none;max-height:220px;overflow:auto;"></div>
  </div>

  <div class="toast" id="toast">已保存</div>

<script>
const W = 32, H = 8;
const canvas = new Array(W * H).fill('#000000');
let painting = false;
let eraseMode = false;
let currentActiveSsid = '';

function toast(msg) {
  const el = document.getElementById('toast');
  el.innerText = msg;
  el.classList.add('show');
  setTimeout(() => el.classList.remove('show'), 2200);
}

function buildGrid() {
  const g = document.getElementById('grid');
  for (let y = 0; y < H; y++) {
    for (let x = 0; x < W; x++) {
      const idx = y * W + x;
      const cell = document.createElement('div');
      cell.className = 'px';
      cell.dataset.idx = idx;
      cell.onpointerdown = (e) => {
        e.preventDefault();
        painting = true;
        eraseMode = (canvas[idx] !== '#000000');
        paintCell(idx, cell);
      };
      cell.onpointerenter = () => { if (painting) paintCell(idx, cell); };
      g.appendChild(cell);
    }
  }
  window.addEventListener('pointerup', () => { painting = false; });
}

function paintCell(idx, el) {
  const col = eraseMode ? '#000000' : document.getElementById('brushColor').value;
  canvas[idx] = col;
  el.style.background = (col === '#000000') ? '#1e293b' : col;
}

function clearCanvas() {
  canvas.fill('#000000');
  document.querySelectorAll('.px').forEach(el => el.style.background = '#1e293b');
}

function hexInt(hexStr) { return parseInt(hexStr.replace('#', ''), 16); }
function intToHex(n) { return '#' + (n >>> 0).toString(16).padStart(6, '0'); }

async function fetchStatus() {
  try {
    const r = await fetch('/api/status');
    const d = await r.json();
    currentActiveSsid = d.ap_mode ? '' : d.ssid;
    document.getElementById('netBadge').innerText = `${d.ssid} (${d.ip})`;
    const wInfo = d.weather_valid ? `西安: ${d.weather_temp.toFixed(1)}°C (${d.weather_label})` : '西安天气获取中...';
    let sTag = ' | 显示中';
    if (d.sleepReason === 'manual_off') sTag = ' | 已手动息屏';
    else if (d.sleepReason === 'night_schedule') sTag = ' | 夜间强制关闭(23:00~10:00)';
    else if (d.sleepReason === 'ble_empty') sTag = ` | BLE无人息屏(已空场${d.bleQuietMin}m)`;
    else if (d.bleAuto && d.bleReady) sTag = ` | BLE有人显示中(rpa5=${(d.bleRpaMa5||0).toFixed(1)}, 近场=${(d.bleRpa78Ma5||0).toFixed(1)})`;
    document.getElementById('statusLine').innerText =
      `时间: ${d.time} (${d.ntp_synced ? 'NTP已同步' : '待同步'}) | ${wInfo}${sTag} | 信号: ${d.rssi} dBm`;
    document.getElementById('brightness').value = d.brightness;
    document.getElementById('briVal').innerText = d.brightness;
    document.getElementById('nightOff').checked = d.nightOff;
    document.getElementById('bleAuto').checked = d.bleAuto;
    document.getElementById('bleHoldMin').value = d.bleHoldMin;
    document.getElementById('holdVal').innerText = d.bleHoldMin;
    document.getElementById('rotate180').checked = d.rotate180;
    document.getElementById('use24h').checked = d.use24h;
    document.getElementById('showSec').checked = d.showSeconds;
    document.getElementById('blinkCol').checked = d.blinkColon;
    document.getElementById('clockColor').value = intToHex(d.clockColor);
    document.getElementById('colonColor').value = intToHex(d.colonColor);
    document.getElementById('bgColor').value = intToHex(d.bgColor);
    document.getElementById('bgGlow').value = d.bgGlow;
    document.getElementById('bgVal').innerText = d.bgGlow;
    document.getElementById('textColor').value = intToHex(d.textColor);
    document.getElementById('customText').value = d.customText;
    document.getElementById('scrollSpeed').value = d.scrollSpeedMs;
    document.getElementById('spdVal').innerText = d.scrollSpeedMs;
    highlightMode(d.mode);
  } catch (e) {}
}

async function fetchWifiList() {
  try {
    const r = await fetch('/api/wifi/list');
    const d = await r.json();
    const box = document.getElementById('wifiList');
    box.innerHTML = '';
    if (!d.networks || d.networks.length === 0) {
      box.innerHTML = '<div class="status">当前未保存任何 Wi-Fi 网络。</div>';
      return;
    }
    d.networks.forEach(item => {
      const row = document.createElement('div');
      row.className = 'wifi-item';
      const label = document.createElement('span');
      const tag = (item.ssid === currentActiveSsid) ? ' [当前已连接]' : '';
      label.textContent = item.ssid + tag;
      if (item.ssid === currentActiveSsid) label.style.color = '#22c55e';
      const btn = document.createElement('button');
      btn.className = 'del';
      btn.innerText = '删除';
      btn.onclick = () => delWifi(item.ssid);
      row.appendChild(label);
      row.appendChild(btn);
      box.appendChild(row);
    });
  } catch (e) {}
}

async function scanWifi() {
  const resBox = document.getElementById('scanResults');
  resBox.innerHTML = '<span class="status">正在扫描 2.4GHz Wi-Fi...</span>';
  try {
    const r = await fetch('/api/wifi/scan');
    const d = await r.json();
    resBox.innerHTML = '';
    if (!d.results || d.results.length === 0) {
      resBox.innerHTML = '<span class="status">未发现可用 2.4G 网络</span>';
      return;
    }
    d.results.forEach(net => {
      const p = document.createElement('span');
      p.className = 'pill';
      p.textContent = `${net.ssid} (${net.rssi}dBm${net.enc ? ' 🔒' : ''})`;
      p.onclick = () => { document.getElementById('wifiSsid').value = net.ssid; };
      resBox.appendChild(p);
    });
  } catch (e) {
    resBox.innerHTML = '<span class="status">扫描失败</span>';
  }
}

async function addWifi(connectNow) {
  const ssid = document.getElementById('wifiSsid').value.trim();
  const pass = document.getElementById('wifiPass').value;
  if (!ssid) return alert('请输入 Wi-Fi 名称');
  const r = await fetch('/api/wifi/add', {
    method: 'POST', headers: {'Content-Type': 'application/json'},
    body: JSON.stringify({ ssid, pass, connectNow })
  });
  const res = await r.json();
  if (!r.ok) return alert(res.error || '保存失败');
  document.getElementById('wifiPass').value = '';
  toast(connectNow ? '已保存，正在切换连接...' : '已添加到 Wi-Fi 列表');
  fetchWifiList();
}

async function delWifi(ssid) {
  await fetch('/api/wifi/delete', {
    method: 'POST', headers: {'Content-Type': 'application/json'},
    body: JSON.stringify({ ssid })
  });
  toast('已删除 ' + ssid);
  fetchWifiList();
}

async function reconnectBest() {
  await fetch('/api/wifi/connect', { method: 'POST' });
  toast('正在重新扫描并连接最佳网络...');
}

function highlightMode(m) {
  for (const i of [0, 1, 2, 3, 4]) {
    const b = document.getElementById('m' + i);
    if (b) b.classList.toggle('active', i === m);
  }
}

async function saveConfig(overrideMode = null) {
  const payload = {
    brightness: Number(document.getElementById('brightness').value),
    nightOff: document.getElementById('nightOff').checked,
    bleAuto: document.getElementById('bleAuto').checked,
    bleHoldMin: Number(document.getElementById('bleHoldMin').value),
    rotate180: document.getElementById('rotate180').checked,
    use24h: document.getElementById('use24h').checked,
    showSeconds: document.getElementById('showSec').checked,
    blinkColon: document.getElementById('blinkCol').checked,
    clockColor: hexInt(document.getElementById('clockColor').value),
    colonColor: hexInt(document.getElementById('colonColor').value),
    bgColor: hexInt(document.getElementById('bgColor').value),
    bgGlow: Number(document.getElementById('bgGlow').value),
    textColor: hexInt(document.getElementById('textColor').value),
    scrollSpeedMs: Number(document.getElementById('scrollSpeed').value),
    customText: document.getElementById('customText').value
  };
  if (overrideMode !== null) payload.mode = overrideMode;
  await fetch('/api/config', {
    method: 'POST', headers: {'Content-Type': 'application/json'},
    body: JSON.stringify(payload)
  });
  if (overrideMode !== null) highlightMode(overrideMode);
  toast('设置已生效');
}

function setMode(m) { saveConfig(m); }
async function sendText() { await saveConfig(1); toast('已切换到文字显示'); }

async function pushCanvas() {
  const ints = canvas.map(c => hexInt(c));
  await fetch('/api/frame', {
    method: 'POST', headers: {'Content-Type': 'application/json'},
    body: JSON.stringify({ pixels: ints })
  });
  highlightMode(2);
  toast('画板已推送到灯板');
}

async function fetchBleStatus() {
  try {
    const r = await fetch('/api/ble/status');
    const d = await r.json();
    const l = d.latest;
    if (!d.ready) {
      document.getElementById('bleStatusLine').innerText = 'BLE 未就绪';
      return;
    }
    const info = l
      ? `总:${l.total} | 房间(≥-75):${l.r75} | 近场RPA:${l.rpa78} | 全局RPA:${l.rpa} | 固定底噪:${l.persistent} | Apple:${l.apple}`
      : '等待首次扫描(约6s)...';
    const occTag = d.occupied ? '有人' : `空场 ${d.quiet_minutes}/${d.hold_minutes}m`;
    document.getElementById('bleStatusLine').innerText =
      `[${occTag}] 采样 ${d.sample_count}/${d.capacity} (${l ? l.time : '--'}) | ${info}`;
  } catch (e) {}
}

async function fetchBleDevices() {
  const box = document.getElementById('bleDevList');
  box.style.display = 'block';
  box.innerHTML = '<div class="status">读取中...</div>';
  try {
    const r = await fetch('/api/ble/devices');
    const d = await r.json();
    box.innerHTML = '';
    if (!d.devices || d.devices.length === 0) {
      box.innerHTML = '<div class="status">最近一次扫描未发现 BLE 设备</div>';
      return;
    }
    d.devices.forEach(x => {
      const row = document.createElement('div');
      row.className = 'wifi-item';
      const left = document.createElement('span');
      const pTag = x.persistent ? ' [固定]' : '';
      const nm = x.name ? (' · ' + x.name) : '';
      left.textContent = `${x.mac} (${x.type}${pTag}) ${x.rssi}dBm${nm}`;
      const right = document.createElement('span');
      right.textContent = `${x.age_sec}s/${x.seen_count}次`;
      row.appendChild(left);
      row.appendChild(right);
      box.appendChild(row);
    });
  } catch (e) {
    box.innerHTML = '<div class="status">读取失败</div>';
  }
}

buildGrid();
fetchStatus().then(fetchWifiList);
fetchBleStatus();
setInterval(() => { fetchStatus(); fetchBleStatus(); }, 5000);
</script>
</body>
</html>
)HTML";

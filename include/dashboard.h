#pragma once

#include <pgmspace.h>

// Giao dien Web Dashboard nhung trong Flash (PROGMEM), hoat dong 100% offline khong can CDN
static const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="vi">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Bridge SHM — Edge AI Dashboard</title>
<style>
  :root {
    --bg: #0f172a; --card: #1e293b; --border: #334155;
    --text: #f1f5f9; --muted: #94a3b8;
    --idle: #64748b; --ok: #22c55e; --warn: #eab308; --danger: #ef4444; --accent: #38bdf8;
  }
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body { font-family: system-ui, -apple-system, sans-serif; background: var(--bg); color: var(--text); padding: 16px; }
  header { display: flex; justify-content: space-between; align-items: center; flex-wrap: wrap; gap: 10px; margin-bottom: 16px; }
  h1 { font-size: 1.25rem; font-weight: 700; }
  .pill { padding: 6px 14px; border-radius: 999px; font-size: 0.85rem; font-weight: 600; background: var(--card); border: 1px solid var(--border); }
  .grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(260px, 1fr)); gap: 14px; margin-bottom: 14px; }
  .card { background: var(--card); border: 1px solid var(--border); border-radius: 12px; padding: 16px; }
  .card h2 { font-size: 0.85rem; color: var(--muted); text-transform: uppercase; letter-spacing: .05em; margin-bottom: 10px; }
  .gauge-wrap { display: flex; flex-direction: column; align-items: center; }
  .state-badge { margin-top: 8px; padding: 6px 16px; border-radius: 999px; font-weight: 700; font-size: 0.9rem; }
  .metrics { display: grid; grid-template-columns: 1fr 1fr; gap: 10px; }
  .metric { background: rgba(15,23,42,.55); border-radius: 8px; padding: 12px; }
  .metric .lbl { font-size: 0.75rem; color: var(--muted); }
  .metric .val { font-size: 1.35rem; font-weight: 700; margin-top: 4px; color: var(--accent); }
  canvas { width: 100%; height: 220px; display: block; background: rgba(15,23,42,.55); border-radius: 8px; }
  .banner { background: rgba(234,179,8,.15); border: 1px solid var(--warn); color: #fde047; padding: 10px 14px; border-radius: 8px; margin-bottom: 14px; font-size: 0.85rem; display: none; }
</style>
</head>
<body>
<header>
  <h1>Bridge SHM — Edge AI (ESP32-S3)</h1>
  <div id="wsStatus" class="pill">Dang ket noi WebSocket...</div>
</header>

<div id="demoBanner" class="banner">
  Che do Demo (AI_MODEL_TRAINED = 0): Hay chay <code>ai_training/train_autoencoder.py</code> de nap mo hinh INT8 that.
</div>

<div class="grid">
  <div class="card gauge-wrap">
    <h2>Chi so suc khoe cau (Health Index)</h2>
    <svg width="180" height="110" viewBox="0 0 180 110">
      <path d="M 20 95 A 70 70 0 0 1 160 95" fill="none" stroke="#334155" stroke-width="14" stroke-linecap="round"/>
      <path id="gaugeArc" d="M 20 95 A 70 70 0 0 1 160 95" fill="none" stroke="#22c55e" stroke-width="14" stroke-linecap="round" stroke-dasharray="220" stroke-dashoffset="0"/>
      <text id="hiText" x="90" y="88" text-anchor="middle" fill="#f1f5f9" font-size="28" font-weight="700">--%</text>
    </svg>
    <div id="stateBadge" class="state-badge" style="background:var(--idle)">CHO KICH THICH</div>
  </div>

  <div class="card">
    <h2>Thong so thoi gian thuc</h2>
    <div class="metrics">
      <div class="metric"><div class="lbl">RMS Rung (truc Z)</div><div id="mRms" class="val">0.0000 g</div></div>
      <div class="metric"><div class="lbl">Tan so dinh (FFT)</div><div id="mPeak" class="val">0.00 Hz</div></div>
      <div class="metric"><div class="lbl">Anomaly Score (EMA)</div><div id="mScore" class="val">0.0000</div></div>
      <div class="metric"><div class="lbl">Do tre suy luan AI</div><div id="mLat" class="val">0.0 ms</div></div>
    </div>
  </div>
</div>

<div class="grid">
  <div class="card">
    <h2>Pho tan so FFT (1 – 25 Hz)</h2>
    <canvas id="fftCanvas" width="520" height="220"></canvas>
  </div>
  <div class="card">
    <h2>Lich su Anomaly Score (MSE)</h2>
    <canvas id="scoreCanvas" width="520" height="220"></canvas>
  </div>
</div>

<script>
const scoreHistory = [];
const MAX_POINTS = 60;
const STATE_META = {
  IDLE:    { text: 'CHO KICH THICH (IDLE)', color: '#64748b' },
  NORMAL:  { text: 'BINH THUONG',           color: '#22c55e' },
  WARNING: { text: 'CANH BAO SOM',          color: '#eab308' },
  DANGER:  { text: 'NGUY HIEM / HU HONG',   color: '#ef4444' }
};

function drawFFT(bins) {
  const c = document.getElementById('fftCanvas');
  const ctx = c.getContext('2d');
  const W = c.width, H = c.height, pad = 28;
  ctx.clearRect(0, 0, W, H);
  if (!bins || !bins.length) return;
  const maxV = Math.max(0.05, ...bins);
  const bw = (W - pad * 2) / bins.length;
  ctx.fillStyle = '#38bdf8';
  for (let i = 0; i < bins.length; i++) {
    const h = (bins[i] / maxV) * (H - pad * 1.6);
    ctx.fillRect(pad + i * bw, H - pad - h, Math.max(2, bw - 1), h);
  }
  ctx.fillStyle = '#94a3b8';
  ctx.font = '11px system-ui';
  ctx.fillText('0.4 Hz', pad, H - 8);
  ctx.fillText('12.5 Hz', W / 2 - 18, H - 8);
  ctx.fillText('25.0 Hz', W - pad - 42, H - 8);
}

function drawScore(tWarn, tDanger) {
  const c = document.getElementById('scoreCanvas');
  const ctx = c.getContext('2d');
  const W = c.width, H = c.height, pad = 28;
  ctx.clearRect(0, 0, W, H);
  const maxY = Math.max(tDanger * 1.4, ...scoreHistory, 0.01);
  const yOf = v => H - pad - (v / maxY) * (H - pad * 1.5);

  // Duong nguong Warning & Danger
  ctx.setLineDash([5, 4]);
  ctx.strokeStyle = '#eab308';
  ctx.beginPath(); ctx.moveTo(pad, yOf(tWarn)); ctx.lineTo(W - 10, yOf(tWarn)); ctx.stroke();
  ctx.strokeStyle = '#ef4444';
  ctx.beginPath(); ctx.moveTo(pad, yOf(tDanger)); ctx.lineTo(W - 10, yOf(tDanger)); ctx.stroke();
  ctx.setLineDash([]);

  if (scoreHistory.length < 2) return;
  ctx.strokeStyle = '#38bdf8';
  ctx.lineWidth = 2;
  ctx.beginPath();
  scoreHistory.forEach((v, idx) => {
    const x = pad + (idx / (MAX_POINTS - 1)) * (W - pad - 10);
    const y = yOf(v);
    if (idx === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
  });
  ctx.stroke();
}

function connectWS() {
  const ws = new WebSocket(`ws://${location.hostname}:81/`);
  const st = document.getElementById('wsStatus');
  ws.onopen = () => { st.textContent = 'Da ket noi ESP32-S3'; st.style.borderColor = '#22c55e'; };
  ws.onclose = () => { st.textContent = 'Mat ket noi — thu lai...'; st.style.borderColor = '#ef4444'; setTimeout(connectWS, 2000); };
  ws.onmessage = (ev) => {
    const d = JSON.parse(ev.data);
    document.getElementById('demoBanner').style.display = d.trained ? 'none' : 'block';
    const meta = STATE_META[d.state] || STATE_META.IDLE;
    document.getElementById('hiText').textContent = `${d.hi.toFixed(0)}%`;
    const arc = document.getElementById('gaugeArc');
    arc.style.stroke = meta.color;
    arc.style.strokeDashoffset = (220 * (1 - Math.max(0, Math.min(100, d.hi)) / 100)).toFixed(1);
    const badge = document.getElementById('stateBadge');
    badge.textContent = meta.text;
    badge.style.background = meta.color;
    document.getElementById('mRms').textContent = `${d.rms.toFixed(4)} g`;
    document.getElementById('mPeak').textContent = `${d.peak_hz.toFixed(2)} Hz`;
    document.getElementById('mScore').textContent = d.score.toFixed(5);
    document.getElementById('mLat').textContent = `${(d.infer_us / 1000).toFixed(2)} ms`;

    scoreHistory.push(d.score);
    if (scoreHistory.length > MAX_POINTS) scoreHistory.shift();
    drawFFT(d.fft);
    drawScore(d.t_warn, d.t_danger);
  };
}
connectWS();
</script>
</body>
</html>
)rawliteral";

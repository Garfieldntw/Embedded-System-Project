// ==========================================
// 1. CONFIGURATION (based on docs/firebase-schema.json)
// ==========================================
const DEVICE_ID = "STATION_01";

// Device is shown OFFLINE if last_seen is older than this, even if status says ONLINE
// TODO: align with the NodeMCU heartbeat interval
const STALE_AFTER_MS = 2 * 60 * 1000;

// Countdown card turns yellow when the next dose is this close
const DUE_SOON_MS = 15 * 60 * 1000;

// How many days the daily chart shows
const CHART_DAYS = 14;

// Known dose_logs status values (anything else is shown as-is)
const DOSE_STATUS = {
  TAKEN_ON_TIME: { text: "Taken on time", tone: "ok", symbol: "✓" },
  MISSED: { text: "Missed", tone: "miss", symbol: "✕" },
};

// TODO: agree on the full list of alarm_state values with firmware (schema only has "IDLE")
const ALERT_ALARM_STATES = ["ALARM_DUE"];

const state = {
  connected: false,
  device: null,
  schedules: [],
  logs: [],
  analytics: null,
};

let db = null;
let svc = null; // services/pillStationService.js

// ==========================================
// 2. HELPERS
// ==========================================
const $ = (id) => document.getElementById(id);

function el(tag, className, text) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text !== undefined) node.textContent = text;
  return node;
}

function esc(value) {
  return String(value).replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);
}

function parseIso(iso) {
  if (!iso) return null;
  const d = new Date(iso);
  return Number.isNaN(d.getTime()) ? null : d;
}

// "2026-11-27" -> local Date (not UTC)
function parseDateOnly(str) {
  const m = /^(\d{4})-(\d{2})-(\d{2})$/.exec(str || "");
  return m ? new Date(Number(m[1]), Number(m[2]) - 1, Number(m[3])) : null;
}

const formatTime = (d) => d.toLocaleTimeString("en-GB");
const formatDate = (d) => d.toLocaleDateString("en-GB", { day: "2-digit", month: "short", year: "numeric" });
const formatShortDate = (d) => d.toLocaleDateString("en-GB", { day: "numeric", month: "short" });

function plural(n, unit) {
  return `${n} ${unit}${n === 1 ? "" : "s"}`;
}

function timeAgo(d) {
  const sec = Math.max(0, Math.round((Date.now() - d.getTime()) / 1000));
  if (sec < 60) return `${plural(sec, "second")} ago`;
  if (sec < 3600) return `${plural(Math.floor(sec / 60), "minute")} ago`;
  if (sec < 86400) return `${plural(Math.floor(sec / 3600), "hour")} ago`;
  return `${plural(Math.floor(sec / 86400), "day")} ago`;
}

function formatDuration(ms) {
  const totalSec = Math.max(0, Math.floor(ms / 1000));
  const h = Math.floor(totalSec / 3600);
  const m = Math.floor((totalSec % 3600) / 60);
  const s = totalSec % 60;
  if (h > 0) return `${h}h ${String(m).padStart(2, "0")}m`;
  return `${m}m ${String(s).padStart(2, "0")}s`;
}

let toastTimer = null;
function showToast(message) {
  const toast = $("toast");
  toast.textContent = message;
  toast.classList.add("show");
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => toast.classList.remove("show"), 2500);
}

function isDeviceOnline() {
  const lastSeen = parseIso(state.device?.last_seen);
  return (
    state.device?.status === "ONLINE" &&
    lastSeen !== null &&
    Date.now() - lastSeen.getTime() <= STALE_AFTER_MS
  );
}

// Next upcoming enabled schedule, as { schedule, at: Date }
function findNextDose() {
  const now = new Date();
  let best = null;
  state.schedules.forEach((s) => {
    const m = /^(\d{2}):(\d{2})$/.exec(s.time || "");
    if (!s.enabled || !m) return;
    const at = new Date(now);
    at.setHours(Number(m[1]), Number(m[2]), 0, 0);
    if (at <= now) at.setDate(at.getDate() + 1);
    if (!best || at < best.at) best = { schedule: s, at };
  });
  return best;
}

// ==========================================
// 3. RENDER: LEFT COLUMN
// ==========================================
function renderConnection() {
  const pill = $("statusPill");
  const text = $("statusText");
  const lastSeen = parseIso(state.device?.last_seen);
  let online = false;

  if (!db) {
    text.textContent = "Firebase not configured";
  } else if (!state.connected) {
    text.textContent = "Disconnected";
  } else if (!state.device) {
    text.textContent = "No device data";
  } else {
    online = isDeviceOnline();
    text.textContent = online ? "ONLINE" : "OFFLINE";
  }
  pill.className = `status-pill ${online ? "online" : "offline"}`;
  pill.title = lastSeen ? `Last seen ${timeAgo(lastSeen)}` : "";
}

function renderDevice() {
  const device = state.device || {};
  const lastSeen = parseIso(device.last_seen);

  $("lastSeenTime").textContent = lastSeen ? formatTime(lastSeen) : "--:--:--";
  $("lastSeenDate").textContent = lastSeen ? formatDate(lastSeen) : "-";
  $("lastSeenAgo").textContent = lastSeen ? `Updated ${timeAgo(lastSeen)}` : "-";

  const alarmState = device.alarm_state || "-";
  const alarmEl = $("alarmStateText");
  alarmEl.textContent = alarmState;
  alarmEl.className = ALERT_ALARM_STATES.includes(alarmState) ? "sub-value alarm" : "sub-value";

  const waterText = $("waterStatusText");
  const waterIcon = $("waterBadgeIcon");
  if (typeof device.water_ok !== "boolean") {
    waterText.textContent = "-";
    waterText.className = "water-text";
    waterIcon.textContent = "?";
    waterIcon.className = "badge-circle info";
  } else if (device.water_ok) {
    waterText.textContent = "OK";
    waterText.className = "water-text ok";
    waterIcon.textContent = "✓";
    waterIcon.className = "badge-circle ok";
  } else {
    waterText.textContent = "LOW";
    waterText.className = "water-text low";
    waterIcon.textContent = "!";
    waterIcon.className = "badge-circle warn";
  }

  const filling = $("waterFillingText");
  if (typeof device.water_filling !== "boolean") {
    filling.textContent = "-";
    filling.className = "sub-value";
  } else {
    filling.textContent = device.water_filling ? "Filling…" : "Idle";
    filling.className = device.water_filling ? "sub-value filling" : "sub-value";
  }

  renderFillButton();
}

let fillPending = false; // true while the Firebase write is in flight

function renderFillButton() {
  const btn = $("fillWaterBtn");
  let reason = "";
  if (!svc) reason = "Not connected to Firebase";
  else if (!isDeviceOnline()) reason = "Station is offline";
  else if (state.device?.water_filling === true) reason = "Refill in progress";
  else if (fillPending) reason = "Sending…";

  btn.disabled = reason !== "";
  btn.title = reason || "Start refilling the water tank";
}

function renderCountdown() {
  const card = $("nextDoseCard");
  const next = findNextDose();

  if (!next) {
    card.classList.remove("soon");
    $("nextDoseBadge").hidden = true;
    $("nextDoseTime").textContent = "--:--";
    $("nextDoseLabel").textContent = "No upcoming dose";
    $("nextDoseRemaining").textContent = "-";
    return;
  }

  const remaining = next.at.getTime() - Date.now();
  const soon = remaining <= DUE_SOON_MS;
  const isTomorrow = next.at.getDate() !== new Date().getDate();

  card.classList.toggle("soon", soon);
  $("nextDoseBadge").hidden = !soon;
  $("nextDoseTime").textContent = next.schedule.time;
  $("nextDoseLabel").textContent =
    `${next.schedule.label || "Scheduled dose"}${isTomorrow ? " · Tomorrow" : ""}`;
  $("nextDoseRemaining").textContent = formatDuration(remaining);
}

function renderSchedules() {
  const list = $("scheduleList");
  list.innerHTML = "";

  if (state.schedules.length === 0) {
    list.appendChild(el("li", "schedule-empty", "No schedules yet"));
  }

  state.schedules.forEach((s) => {
    const li = el("li", "schedule-item");

    const info = el("div", "schedule-info");
    info.appendChild(el("span", "schedule-time mono", s.time || "--:--"));
    info.appendChild(el("span", "schedule-label", s.label || ""));

    const actions = el("div", "schedule-actions");

    const toggle = el("label", "switch");
    toggle.title = s.enabled ? "Disable reminder" : "Enable reminder";
    const checkbox = el("input");
    checkbox.type = "checkbox";
    checkbox.checked = s.enabled === true;
    checkbox.setAttribute("aria-label", `Enable ${s.time}`);
    checkbox.addEventListener("change", () => handleToggleSchedule(s.id, checkbox.checked));
    toggle.append(checkbox, el("span", "slider"));

    const del = el("button", "btn-delete", "×");
    del.type = "button";
    del.title = "Delete schedule";
    del.setAttribute("aria-label", `Delete ${s.time}`);
    del.addEventListener("click", () => handleDeleteSchedule(s.id, s.time));

    actions.append(toggle, el("span", "schedule-divider"), del);
    li.append(info, actions);
    list.appendChild(li);
  });

  renderCountdown();
}

// ==========================================
// 4. RENDER: RIGHT COLUMN
// ==========================================
function renderStats() {
  const a = state.analytics;
  const has = a && a.totalDoses > 0;

  $("statsSubtitle").textContent = has
    ? `Based on ${plural(a.totalDoses, "logged dose")}`
    : "No doses logged yet";
  $("statRate").textContent = has ? `${a.adherenceRate}%` : "-";
  $("statStreak").textContent = has ? plural(a.currentStreak, "dose") : "-";
  $("statTaken").textContent = has ? a.takenCount : "-";
  $("statMissed").textContent = has ? a.missedCount : "-";

  renderDailyChart();
}

function roundedTopPath(x, y, w, h, r) {
  r = Math.min(r, h, w / 2);
  return `M${x},${y + h}V${y + r}Q${x},${y} ${x + r},${y}H${x + w - r}Q${x + w},${y} ${x + w},${y + r}V${y + h}Z`;
}

function renderDailyChart() {
  const wrap = $("dailyChart");
  const tooltip = $("chartTooltip");
  wrap.querySelector("svg, .chart-empty")?.remove();
  tooltip.hidden = true;

  const days = (state.analytics?.dailyStats || []).slice(-CHART_DAYS);
  if (days.length === 0) {
    wrap.insertBefore(el("p", "chart-empty", "No data to chart yet"), tooltip);
    return;
  }

  const W = Math.max(wrap.clientWidth, 240);
  const H = 170;
  const M = { top: 10, right: 6, bottom: 24, left: 26 };
  const plotW = W - M.left - M.right;
  const plotH = H - M.top - M.bottom;

  const maxTotal = Math.max(1, ...days.map((d) => d.taken + d.missed));
  const step = Math.max(1, Math.ceil(maxTotal / 4));
  const yMax = step * Math.ceil(maxTotal / step);
  const y = (v) => M.top + plotH - (v / yMax) * plotH;

  const band = plotW / days.length;
  const barW = Math.min(24, band * 0.6);
  const labelEvery = Math.max(1, Math.ceil(days.length / Math.floor(plotW / 48)));
  const GAP = 2;

  let svg = "";
  for (let v = 0; v <= yMax; v += step) {
    const yy = Math.round(y(v)) + 0.5;
    svg += `<line class="${v === 0 ? "axis" : "grid"}" x1="${M.left}" x2="${W - M.right}" y1="${yy}" y2="${yy}"/>`;
    svg += `<text class="tick" x="${M.left - 6}" y="${yy}" text-anchor="end" dominant-baseline="middle">${v}</text>`;
  }

  days.forEach((d, i) => {
    const x = M.left + i * band + (band - barW) / 2;
    const hTaken = (d.taken / yMax) * plotH;
    const hMissed = (d.missed / yMax) * plotH;
    const base = M.top + plotH;

    if (d.taken > 0) {
      const top = base - hTaken;
      svg += d.missed > 0
        ? `<rect class="bar taken" x="${x}" y="${top}" width="${barW}" height="${hTaken}"/>`
        : `<path class="bar taken" d="${roundedTopPath(x, top, barW, hTaken, 4)}"/>`;
    }
    if (d.missed > 0) {
      const gap = d.taken > 0 ? GAP : 0;
      const top = base - hTaken - hMissed;
      svg += `<path class="bar missed" d="${roundedTopPath(x, top, barW, Math.max(1, hMissed - gap), 4)}"/>`;
    }

    // Count from the newest day so the latest date is always labeled without collisions
    if ((days.length - 1 - i) % labelEvery === 0) {
      const date = parseDateOnly(d.date);
      svg += `<text class="tick" x="${M.left + i * band + band / 2}" y="${H - 6}" text-anchor="middle">${esc(date ? formatShortDate(date) : d.date)}</text>`;
    }
    // Hover target covers the whole column, bigger than the bar itself
    svg += `<rect class="hit" data-i="${i}" x="${M.left + i * band}" y="${M.top}" width="${band}" height="${plotH}"/>`;
  });

  const totalTaken = days.reduce((s, d) => s + d.taken, 0);
  const totalMissed = days.reduce((s, d) => s + d.missed, 0);
  wrap.insertAdjacentHTML(
    "afterbegin",
    `<svg width="${W}" height="${H}" viewBox="0 0 ${W} ${H}" role="img" aria-label="Daily doses over the last ${days.length} days: ${totalTaken} taken on time, ${totalMissed} missed">${svg}</svg>`,
  );

  const svgEl = wrap.querySelector("svg");
  const show = (target) => {
    const i = Number(target.dataset.i);
    const d = days[i];
    const date = parseDateOnly(d.date);
    svgEl.querySelectorAll(".hit.active").forEach((n) => n.classList.remove("active"));
    target.classList.add("active");
    tooltip.innerHTML = `
      <p class="tt-title">${esc(date ? formatDate(date) : d.date)}</p>
      <p><span class="legend-swatch taken"></span>Taken on time <b>${d.taken}</b></p>
      <p><span class="legend-swatch missed"></span>Missed <b>${d.missed}</b></p>`;
    tooltip.hidden = false;
    const cx = M.left + i * band + band / 2;
    const left = Math.min(Math.max(cx - tooltip.offsetWidth / 2, 0), W - tooltip.offsetWidth);
    tooltip.style.left = `${left}px`;
    tooltip.style.top = `${Math.max(0, y(d.taken + d.missed) - tooltip.offsetHeight - 8)}px`;
  };
  svgEl.querySelectorAll(".hit").forEach((hit) => {
    hit.addEventListener("pointerenter", () => show(hit));
    hit.addEventListener("click", () => show(hit));
  });
  svgEl.addEventListener("pointerleave", () => {
    tooltip.hidden = true;
    svgEl.querySelectorAll(".hit.active").forEach((n) => n.classList.remove("active"));
  });
}

function renderLogs() {
  const tbody = $("logsTableBody");
  const keyword = $("searchInput").value.trim().toLowerCase();

  const rows = state.logs.filter((log) => {
    if (!keyword) return true;
    const statusText = DOSE_STATUS[log.status]?.text || "";
    return [log.date, log.scheduled_time, log.status, statusText]
      .some((v) => String(v || "").toLowerCase().includes(keyword));
  });

  $("logCountText").textContent = rows.length;
  tbody.innerHTML = "";

  if (rows.length === 0) {
    const tr = el("tr");
    const td = el("td", "empty-row", keyword ? "No matching logs" : "No dose logs yet");
    td.colSpan = 4;
    tr.appendChild(td);
    tbody.appendChild(tr);
    return;
  }

  rows.forEach((log) => {
    const meta = DOSE_STATUS[log.status] || { text: log.status || "UNKNOWN", tone: "info", symbol: "•" };
    const actual = parseIso(log.actual_timestamp);

    const tr = el("tr");
    tr.appendChild(el("td", "mono", log.date || "-"));
    tr.appendChild(el("td", "mono bold", log.scheduled_time || "-"));
    tr.appendChild(el("td", "mono", actual ? formatTime(actual) : "—"));

    const statusTd = el("td");
    const cell = el("span", `status-cell ${meta.tone}`);
    cell.append(el("span", `badge-circle ${meta.tone}`, meta.symbol), document.createTextNode(meta.text));
    statusTd.appendChild(cell);
    tr.appendChild(statusTd);

    tbody.appendChild(tr);
  });
}

// ==========================================
// 5. SCHEDULE ACTIONS (via pillStationService)
// ==========================================
function requireService() {
  if (!svc) {
    showToast("Not connected to Firebase");
    return false;
  }
  return true;
}

async function handleAddSchedule(event) {
  event.preventDefault();
  if (!requireService()) return;

  const time = $("timeInput").value;
  const label = $("labelInput").value.trim();
  const enabled = $("enabledInput").checked;

  if (state.schedules.some((s) => s.time === time)) {
    showToast(`A schedule at ${time} already exists`);
    return;
  }

  try {
    await svc.addSchedule({ time, label, enabled });
    $("labelInput").value = "";
    showToast(`Schedule ${time} added`);
  } catch (err) {
    console.error(err);
    showToast("Failed to save schedule");
  }
}

async function handleToggleSchedule(id, enabled) {
  if (!requireService()) return renderSchedules();
  try {
    await svc.updateSchedule(id, { enabled });
  } catch (err) {
    console.error(err);
    showToast("Failed to update schedule");
    renderSchedules();
  }
}

async function handleDeleteSchedule(id, time) {
  if (!requireService()) return;
  if (!confirm(`Delete the ${time || id} schedule?`)) return;
  try {
    await svc.deleteSchedule(id);
    showToast(`Schedule ${time || id} deleted`);
  } catch (err) {
    console.error(err);
    showToast("Failed to delete schedule");
  }
}

// ==========================================
// 6. DEVICE ACTIONS
// ==========================================
async function handleFillWater() {
  if (!requireService()) return;
  fillPending = true;
  renderFillButton();
  try {
    await svc.requestWaterFill();
    showToast("Refill requested");
  } catch (err) {
    console.error(err);
    showToast("Failed to request refill");
  } finally {
    fillPending = false;
    renderFillButton();
  }
}

// ==========================================
// 7. INITIALIZATION & REAL-TIME LISTENERS
// ==========================================
async function init() {
  $("deviceIdText").textContent = DEVICE_ID;
  $("scheduleForm").addEventListener("submit", handleAddSchedule);
  $("searchInput").addEventListener("input", renderLogs);
  $("fillWaterBtn").addEventListener("click", handleFillWater);

  renderDevice();
  renderSchedules();
  renderStats();
  renderLogs();

  try {
    // Dynamic import so the page still renders if .env is not configured
    ({ db } = await import("./services/firebase.js"));
    svc = await import("./services/pillStationService.js");
  } catch (err) {
    console.error("Firebase init failed:", err);
    renderConnection();
    showToast("Cannot connect to Firebase — check your .env file");
    return;
  }
  renderConnection();

  const { ref, onValue } = await import("firebase/database");
  onValue(ref(db, ".info/connected"), (snap) => {
    state.connected = snap.val() === true;
    renderConnection();
  });

  svc.subscribeDeviceStatus((device) => {
    state.device = device;
    renderConnection();
    renderDevice();
  });

  svc.subscribeSchedules((list) => {
    state.schedules = list;
    renderSchedules();
  });

  svc.subscribeDoseLogs(({ logs, analytics }) => {
    state.logs = logs;
    state.analytics = analytics;
    renderStats();
    renderLogs();
  });

  // Keep countdown, "x ago" text and ONLINE/OFFLINE in sync with the clock
  setInterval(() => {
    renderCountdown();
    renderDevice();
    renderConnection();
  }, 1000);

  // Redraw chart when its width changes
  let lastWidth = 0;
  new ResizeObserver(([entry]) => {
    const w = Math.round(entry.contentRect.width);
    if (w !== lastWidth) {
      lastWidth = w;
      renderDailyChart();
    }
  }).observe($("dailyChart"));
}

init();

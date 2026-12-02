import { ref, onValue, set, update, remove } from "firebase/database";

// ==========================================
// 1. CONFIGURATION (อิงตาม docs/firebase-schema.json)
// ==========================================
const DEVICE_ID = "STATION_01";

const PATHS = {
  device: `devices/${DEVICE_ID}`,
  schedules: `schedules/${DEVICE_ID}`,
  doseLogs: `dose_logs/${DEVICE_ID}`,
};

// ค่า status ของ dose_logs ที่รู้จัก (ค่าอื่นจะแสดงเป็นข้อความดิบ)
const DOSE_STATUS = {
  TAKEN_ON_TIME: { text: "Taken on time", tone: "ok", symbol: "✓" },
  MISSED: { text: "Missed", tone: "miss", symbol: "✕" },
};

// TODO: ตกลงค่า alarm_state ทั้งหมดกับฝั่ง firmware (schema ตอนนี้มีแค่ "IDLE")
const ALERT_ALARM_STATES = ["ALARM_DUE"];

const state = {
  connected: false,
  device: null, // devices/{id}
  schedules: {}, // schedules/{id}
  logs: {}, // dose_logs/{id}
};

let db = null;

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

function parseIso(iso) {
  if (!iso) return null;
  const d = new Date(iso);
  return Number.isNaN(d.getTime()) ? null : d;
}

function formatTime(d) {
  return d.toLocaleTimeString("en-GB");
}

function formatDate(d) {
  return d.toLocaleDateString("en-GB", { day: "2-digit", month: "short", year: "numeric" });
}

function timeAgo(d) {
  const sec = Math.max(0, Math.round((Date.now() - d.getTime()) / 1000));
  if (sec < 60) return `${sec} วินาทีที่แล้ว`;
  if (sec < 3600) return `${Math.floor(sec / 60)} นาทีที่แล้ว`;
  if (sec < 86400) return `${Math.floor(sec / 3600)} ชั่วโมงที่แล้ว`;
  return `${Math.floor(sec / 86400)} วันที่แล้ว`;
}

let toastTimer = null;
function showToast(message) {
  const toast = $("toast");
  toast.textContent = message;
  toast.classList.add("show");
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => toast.classList.remove("show"), 2500);
}

function sortedSchedules() {
  return Object.entries(state.schedules)
    .map(([id, s]) => ({ id, ...s }))
    .sort((a, b) => (a.time || "").localeCompare(b.time || ""));
}

// ==========================================
// 3. RENDER UI FUNCTIONS
// ==========================================
function renderConnection() {
  const pill = $("statusPill");
  const text = $("statusText");

  if (!db) {
    pill.className = "status-pill offline";
    text.textContent = "Firebase not configured";
  } else if (!state.connected) {
    pill.className = "status-pill offline";
    text.textContent = "Disconnected";
  } else if (!state.device) {
    pill.className = "status-pill offline";
    text.textContent = "No device data";
  } else {
    const status = state.device.status || "UNKNOWN";
    pill.className = `status-pill ${status === "ONLINE" ? "online" : "offline"}`;
    text.textContent = status;
  }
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
  $("waterFillingText").hidden = device.water_filling !== true;
}

function renderNextSchedule() {
  const enabled = sortedSchedules().filter((s) => s.enabled && s.time);
  const display = $("nextSchedDisplay");

  if (enabled.length === 0) {
    display.textContent = "OFF";
    return;
  }
  const now = new Date();
  const nowHHMM = `${String(now.getHours()).padStart(2, "0")}:${String(now.getMinutes()).padStart(2, "0")}`;
  const next = enabled.find((s) => s.time > nowHHMM);
  display.textContent = next ? next.time : `${enabled[0].time} (พรุ่งนี้)`;
}

function renderSchedules() {
  const list = $("scheduleList");
  list.innerHTML = "";
  const items = sortedSchedules();

  if (items.length === 0) {
    list.appendChild(el("li", "schedule-empty", "ยังไม่มีตารางเวลา"));
  }

  items.forEach((s) => {
    const li = el("li", "schedule-item");

    const info = el("div", "schedule-info");
    info.appendChild(el("span", "schedule-time mono", s.time || "--:--"));
    info.appendChild(el("span", "schedule-label", s.label || ""));

    const actions = el("div", "schedule-actions");

    const toggle = el("label", "switch");
    toggle.title = s.enabled ? "ปิดการแจ้งเตือน" : "เปิดการแจ้งเตือน";
    const checkbox = el("input");
    checkbox.type = "checkbox";
    checkbox.checked = s.enabled === true;
    checkbox.addEventListener("change", () => toggleSchedule(s.id, checkbox.checked));
    toggle.append(checkbox, el("span", "slider"));

    const del = el("button", "btn-delete", "✕");
    del.type = "button";
    del.title = "ลบตารางเวลา";
    del.addEventListener("click", () => deleteSchedule(s.id, s.time));

    actions.append(toggle, del);
    li.append(info, actions);
    list.appendChild(li);
  });

  renderNextSchedule();
}

function renderLogs() {
  const tbody = $("logsTableBody");
  const keyword = $("searchInput").value.trim().toLowerCase();

  const rows = Object.entries(state.logs)
    .map(([id, log]) => ({ id, ...log }))
    .sort((a, b) =>
      `${b.date || ""} ${b.scheduled_time || ""}`.localeCompare(`${a.date || ""} ${a.scheduled_time || ""}`),
    )
    .filter((log) => {
      if (!keyword) return true;
      const statusText = DOSE_STATUS[log.status]?.text || "";
      return [log.date, log.scheduled_time, log.status, statusText]
        .some((v) => String(v || "").toLowerCase().includes(keyword));
    });

  $("logCountText").textContent = rows.length;
  tbody.innerHTML = "";

  if (rows.length === 0) {
    const tr = el("tr");
    const td = el("td", "empty-row", keyword ? "ไม่พบข้อมูลที่ค้นหา" : "ยังไม่มีบันทึกการกินยา");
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
// 4. FIREBASE WRITES
// ==========================================
function requireDb() {
  if (!db) {
    showToast("ยังไม่ได้เชื่อมต่อ Firebase");
    return false;
  }
  return true;
}

function nextScheduleId() {
  const nums = Object.keys(state.schedules)
    .map((id) => /^sched_(\d+)$/.exec(id))
    .filter(Boolean)
    .map((m) => Number(m[1]));
  const next = (nums.length ? Math.max(...nums) : 0) + 1;
  return `sched_${String(next).padStart(2, "0")}`;
}

async function handleAddSchedule(event) {
  event.preventDefault();
  if (!requireDb()) return;

  const time = $("timeInput").value;
  const label = $("labelInput").value.trim();
  const enabled = $("enabledInput").checked;

  if (sortedSchedules().some((s) => s.time === time)) {
    showToast(`มีตารางเวลา ${time} อยู่แล้ว`);
    return;
  }

  try {
    await set(ref(db, `${PATHS.schedules}/${nextScheduleId()}`), { time, label, enabled });
    $("labelInput").value = "";
    showToast(`เพิ่มตารางเวลา ${time} แล้ว`);
  } catch (err) {
    console.error(err);
    showToast("บันทึกไม่สำเร็จ");
  }
}

async function toggleSchedule(id, enabled) {
  if (!requireDb()) return renderSchedules();
  try {
    await update(ref(db, `${PATHS.schedules}/${id}`), { enabled });
  } catch (err) {
    console.error(err);
    showToast("อัปเดตไม่สำเร็จ");
    renderSchedules();
  }
}

async function deleteSchedule(id, time) {
  if (!requireDb()) return;
  if (!confirm(`ลบตารางเวลา ${time || id} ?`)) return;
  try {
    await remove(ref(db, `${PATHS.schedules}/${id}`));
    showToast(`ลบตารางเวลา ${time || id} แล้ว`);
  } catch (err) {
    console.error(err);
    showToast("ลบไม่สำเร็จ");
  }
}

// ==========================================
// 5. INITIALIZATION & REAL-TIME LISTENERS
// ==========================================
function onListenError(err) {
  console.error("Firebase listener error:", err);
  showToast("อ่านข้อมูลจาก Firebase ไม่ได้ (ตรวจสอบ Security Rules)");
}

async function init() {
  $("deviceIdText").textContent = DEVICE_ID;
  $("scheduleForm").addEventListener("submit", handleAddSchedule);
  $("searchInput").addEventListener("input", renderLogs);

  renderDevice();
  renderSchedules();
  renderLogs();

  try {
    // import แบบ dynamic เพื่อให้หน้าเว็บยังแสดงได้ แม้ .env ยังตั้งค่าไม่ครบ
    ({ db } = await import("./services/firebase.js"));
  } catch (err) {
    console.error("Firebase init failed:", err);
    renderConnection();
    showToast("เชื่อมต่อ Firebase ไม่ได้ — ตรวจสอบไฟล์ .env");
    return;
  }
  renderConnection();

  onValue(ref(db, ".info/connected"), (snap) => {
    state.connected = snap.val() === true;
    renderConnection();
  });

  onValue(ref(db, PATHS.device), (snap) => {
    state.device = snap.val();
    renderConnection();
    renderDevice();
  }, onListenError);

  onValue(ref(db, PATHS.schedules), (snap) => {
    state.schedules = snap.val() || {};
    renderSchedules();
  }, onListenError);

  onValue(ref(db, PATHS.doseLogs), (snap) => {
    state.logs = snap.val() || {};
    renderLogs();
  }, onListenError);

  // อัปเดตข้อความ "x นาทีที่แล้ว" และ Next Schedule ตามเวลาที่ผ่านไป
  setInterval(() => {
    renderDevice();
    renderNextSchedule();
  }, 10000);
}

init();

import { db } from "./firebase";
import { ref, onValue, get, set, update, push, remove } from "firebase/database";

const DEVICE_ID = "STATION_01";
const MAX_ENABLED_SCHEDULES = 8;
const TIME_24H_REGEX = /^([01]\d|2[0-3]):[0-5]\d$/;

function validateTimeFormat(time) {
  if (typeof time !== "string" || !TIME_24H_REGEX.test(time)) {
    throw new Error('Invalid time format. Expected 24-hour "HH:MM" (e.g., "08:00").');
  }
}

function getBangkokIsoNow() {
  const now = new Date(Date.now() + 7 * 60 * 60 * 1000);
  const pad = (n) => String(n).padStart(2, "0");
  return (
    `${now.getUTCFullYear()}-${pad(now.getUTCMonth() + 1)}-${pad(now.getUTCDate())}` +
    `T${pad(now.getUTCHours())}:${pad(now.getUTCMinutes())}:${pad(now.getUTCSeconds())}+07:00`
  );
}

/* =========================================================
 * 1. LIVE DEVICE STATUS & COMMANDS
 * ========================================================= */
export function subscribeDeviceStatus(callback) {
  const deviceRef = ref(db, `devices/${DEVICE_ID}`);
  return onValue(deviceRef, (snapshot) => {
    callback(snapshot.val() || null);
  });
}

// Request water refill via commands node (NodeMCU sends FILL|1 and resets to false)
export async function requestWaterFill() {
  const fillCmdRef = ref(db, `commands/${DEVICE_ID}/fill`);
  await set(fillCmdRef, true);
}

/* =========================================================
 * 2. SCHEDULE MANAGEMENT (Medication schedule CRUD)
 * ========================================================= */
export function subscribeSchedules(callback) {
  const schedRef = ref(db, `schedules/${DEVICE_ID}`);
  return onValue(schedRef, (snapshot) => {
    const data = snapshot.val() || {};
    const list = Object.entries(data)
      .map(([id, item]) => ({ id, ...item }))
      .sort((a, b) => a.time.localeCompare(b.time));
    callback(list);
  });
}

export async function addSchedule({ time, label = "", enabled = true }) {
  validateTimeFormat(time);

  const schedListRef = ref(db, `schedules/${DEVICE_ID}`);
  const snapshot = await get(schedListRef);
  const existing = snapshot.val() || {};
  const entries = Object.values(existing);

  if (entries.some((item) => item.time === time)) {
    throw new Error(`A schedule for ${time} already exists.`);
  }

  const enabledCount = entries.filter((item) => item.enabled).length;
  if (enabled && enabledCount >= MAX_ENABLED_SCHEDULES) {
    throw new Error(`Maximum of ${MAX_ENABLED_SCHEDULES} enabled schedules reached.`);
  }

  const newRef = push(schedListRef);
  await set(newRef, { time, label: label.trim(), enabled: Boolean(enabled) });
  return newRef.key;
}

export async function updateSchedule(scheduleId, updates) {
  const schedListRef = ref(db, `schedules/${DEVICE_ID}`);
  const snapshot = await get(schedListRef);
  const existing = snapshot.val() || {};
  const current = existing[scheduleId];

  if (!current) {
    throw new Error(`Schedule "${scheduleId}" not found.`);
  }

  if (updates.time !== undefined) {
    validateTimeFormat(updates.time);
    const hasDuplicate = Object.entries(existing).some(
      ([id, item]) => id !== scheduleId && item.time === updates.time
    );
    if (hasDuplicate) {
      throw new Error(`A schedule for ${updates.time} already exists.`);
    }
  }

  const nextEnabled =
    updates.enabled !== undefined ? Boolean(updates.enabled) : Boolean(current.enabled);
  if (nextEnabled && !current.enabled) {
    const enabledCount = Object.values(existing).filter((item) => item.enabled).length;
    if (enabledCount >= MAX_ENABLED_SCHEDULES) {
      throw new Error(`Maximum of ${MAX_ENABLED_SCHEDULES} enabled schedules reached.`);
    }
  }

  const itemRef = ref(db, `schedules/${DEVICE_ID}/${scheduleId}`);
  await update(itemRef, updates);
}

export async function deleteSchedule(scheduleId) {
  const itemRef = ref(db, `schedules/${DEVICE_ID}/${scheduleId}`);
  await remove(itemRef);
}

/* =========================================================
 * 3. DOSE LOGS & ADHERENCE ANALYTICS (Dose history & stats)
 * ========================================================= */
export function subscribeDoseLogs(callback) {
  const logsRef = ref(db, `dose_logs/${DEVICE_ID}`);
  return onValue(logsRef, (snapshot) => {
    const data = snapshot.val() || {};
    const logs = Object.entries(data)
      .map(([id, item]) => ({ id, ...item }))
      .sort((a, b) =>
        `${b.date} ${b.scheduled_time}`.localeCompare(`${a.date} ${a.scheduled_time}`)
      );

    const analytics = calculateAdherenceStats(logs);
    callback({ logs, analytics });
  });
}

export function calculateAdherenceStats(logs) {
  if (!logs || logs.length === 0) {
    return {
      totalDoses: 0,
      takenCount: 0,
      missedCount: 0,
      adherenceRate: 0,
      currentStreak: 0,
      dailyStats: [],
    };
  }

  let takenCount = 0;
  let missedCount = 0;
  const dailyMap = {};

  logs.forEach((log) => {
    if (log.status === "TAKEN_ON_TIME") takenCount++;
    else if (log.status === "MISSED") missedCount++;

    if (!dailyMap[log.date]) {
      dailyMap[log.date] = { date: log.date, taken: 0, missed: 0 };
    }
    if (log.status === "TAKEN_ON_TIME") dailyMap[log.date].taken++;
    else if (log.status === "MISSED") dailyMap[log.date].missed++;
  });

  let currentStreak = 0;
  for (const log of logs) {
    if (log.status === "TAKEN_ON_TIME") currentStreak++;
    else break;
  }

  const totalDoses = takenCount + missedCount;
  const adherenceRate = totalDoses > 0 ? Math.round((takenCount / totalDoses) * 100) : 0;
  const dailyStats = Object.values(dailyMap).sort((a, b) => a.date.localeCompare(b.date));

  return {
    totalDoses,
    takenCount,
    missedCount,
    adherenceRate,
    currentStreak,
    dailyStats,
  };
}

export async function logDoseEvent({ date, scheduled_time, status = "TAKEN_ON_TIME" }) {
  validateTimeFormat(scheduled_time);
  const logsRef = ref(db, `dose_logs/${DEVICE_ID}`);
  const newRef = push(logsRef);
  await set(newRef, {
    date,
    scheduled_time,
    actual_timestamp: status === "TAKEN_ON_TIME" ? getBangkokIsoNow() : "",
    status,
  });
}
import { db } from "./firebase";
import { ref, onValue, set, update, push, remove } from "firebase/database";

const DEVICE_ID = "STATION_01";

/* =========================================================
 * 1. LIVE DEVICE STATUS (Device status, water level, alerts)
 * ========================================================= */
export function subscribeDeviceStatus(callback) {
  const deviceRef = ref(db, `devices/${DEVICE_ID}`);
  return onValue(deviceRef, (snapshot) => {
    callback(snapshot.val() || null);
  });
}

// Ask the station to refill water. Firmware starts the pump when it sees
// water_filling = true and sets it back to false when the refill is done.
export async function requestWaterFill() {
  const deviceRef = ref(db, `devices/${DEVICE_ID}`);
  await update(deviceRef, { water_filling: true });
}

/* =========================================================
 * 2. SCHEDULE MANAGEMENT (Medication schedule CRUD)
 * ========================================================= */
export function subscribeSchedules(callback) {
  const schedRef = ref(db, `schedules/${DEVICE_ID}`);
  return onValue(schedRef, (snapshot) => {
    const data = snapshot.val() || {};
    // Convert object to array and sort chronologically (e.g., 08:00 -> 20:00)
    const list = Object.entries(data)
      .map(([id, item]) => ({ id, ...item }))
      .sort((a, b) => a.time.localeCompare(b.time));
    callback(list);
  });
}

export async function addSchedule({ time, label, enabled = true }) {
  const schedListRef = ref(db, `schedules/${DEVICE_ID}`);
  const newRef = push(schedListRef);
  await set(newRef, { time, label, enabled });
  return newRef.key;
}

export async function updateSchedule(scheduleId, updates) {
  const itemRef = ref(db, `schedules/${DEVICE_ID}/${scheduleId}`);
  await update(itemRef, updates); // e.g., { time: "09:00", enabled: false }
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
      .sort((a, b) => `${b.date} ${b.scheduled_time}`.localeCompare(`${a.date} ${a.scheduled_time}`));
    
    const analytics = calculateAdherenceStats(logs);
    callback({ logs, analytics });
  });
}

// Calculate adherence statistics (% on-time, streak, and daily summary for charts)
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

    // Group logs by date for bar/line chart visualization
    if (!dailyMap[log.date]) {
      dailyMap[log.date] = { date: log.date, taken: 0, missed: 0 };
    }
    if (log.status === "TAKEN_ON_TIME") dailyMap[log.date].taken++;
    else if (log.status === "MISSED") dailyMap[log.date].missed++;
  });

  // Calculate current streak (consecutive recent doses taken on time)
  let currentStreak = 0;
  for (const log of logs) {
    if (log.status === "TAKEN_ON_TIME") currentStreak++;
    else break;
  }

  const totalDoses = takenCount + missedCount;
  const adherenceRate = totalDoses > 0 ? Math.round((takenCount / totalDoses) * 100) : 0;

  // Sort dates chronologically (oldest to newest) for chart X-axis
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

// Log a simulated dose event (useful for testing without physical hardware)
export async function logDoseEvent({ date, scheduled_time, status = "TAKEN_ON_TIME" }) {
  const logsRef = ref(db, `dose_logs/${DEVICE_ID}`);
  const newRef = push(logsRef);
  await set(newRef, {
    date,
    scheduled_time,
    actual_timestamp: status === "TAKEN_ON_TIME" ? new Date().toISOString() : "",
    status,
  });
}
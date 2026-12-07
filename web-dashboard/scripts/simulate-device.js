import fs from "node:fs";
import path from "node:path";
import readline from "node:readline";
import { fileURLToPath } from "node:url";
import { initializeApp } from "firebase/app";
import { getDatabase, ref, onValue, set, update, push } from "firebase/database";

// Load web-dashboard/.env without external dependencies
const __dirname = path.dirname(fileURLToPath(import.meta.url));
const envPath = path.resolve(__dirname, "../.env");
if (!fs.existsSync(envPath)) {
  console.error("Missing web-dashboard/.env file.");
  process.exit(1);
}

const env = {};
for (const line of fs.readFileSync(envPath, "utf8").split(/\r?\n/)) {
  const trimmed = line.trim();
  if (!trimmed || trimmed.startsWith("#")) continue;
  const idx = trimmed.indexOf("=");
  if (idx !== -1) env[trimmed.slice(0, idx).trim()] = trimmed.slice(idx + 1).trim();
}

const app = initializeApp({
  apiKey: env.VITE_FIREBASE_API_KEY,
  authDomain: env.VITE_FIREBASE_AUTH_DOMAIN,
  databaseURL: env.VITE_FIREBASE_DATABASE_URL,
  projectId: env.VITE_FIREBASE_PROJECT_ID,
  storageBucket: env.VITE_FIREBASE_STORAGE_BUCKET,
  messagingSenderId: env.VITE_FIREBASE_MESSAGING_SENDER_ID,
  appId: env.VITE_FIREBASE_APP_ID,
});

const db = getDatabase(app);
const DEVICE_ID = "STATION_01";
const HEARTBEAT_MS = 30_000;
const FILL_DURATION_MS = 4_000;
const RESULT_HOLD_MS = 2_000;

let currentWaterOk = true;
let resultHoldTimer = null;

function getBangkokDateTime() {
  const now = new Date(Date.now() + 7 * 60 * 60 * 1000);
  const pad = (n) => String(n).padStart(2, "0");
  const date = `${now.getUTCFullYear()}-${pad(now.getUTCMonth() + 1)}-${pad(now.getUTCDate())}`;
  const time = `${pad(now.getUTCHours())}:${pad(now.getUTCMinutes())}`;
  const iso = `${date}T${time}:${pad(now.getUTCSeconds())}+07:00`;
  return { date, time, iso };
}

function scheduleIdleReset() {
  if (resultHoldTimer) clearTimeout(resultHoldTimer);
  resultHoldTimer = setTimeout(async () => {
    const { iso } = getBangkokDateTime();
    await update(ref(db, `devices/${DEVICE_ID}`), {
      alarm_state: "IDLE",
      last_seen: iso,
    });
    console.log("[UART RX <- STM32] STATE|IDLE (auto-reset after 2 s)");
  }, RESULT_HOLD_MS);
}

/* 0. Track current water_ok state from Firebase */
onValue(ref(db, `devices/${DEVICE_ID}/water_ok`), (snapshot) => {
  if (typeof snapshot.val() === "boolean") {
    currentWaterOk = snapshot.val();
  }
});

/* 1. Heartbeat every 30 s */
async function sendHeartbeat() {
  const { iso } = getBangkokDateTime();
  await update(ref(db, `devices/${DEVICE_ID}`), {
    status: "ONLINE",
    last_seen: iso,
  });
  console.log(`[HEARTBEAT] devices/${DEVICE_ID} -> ONLINE (${iso})`);
}

/* 2. Watch schedules -> print SCHED|... for STM32 */
onValue(ref(db, `schedules/${DEVICE_ID}`), (snapshot) => {
  const data = snapshot.val() || {};
  const enabledTimes = Object.values(data)
    .filter((item) => item && item.enabled && item.time)
    .map((item) => item.time)
    .sort((a, b) => a.localeCompare(b))
    .slice(0, 8);

  const uartLine = enabledTimes.length > 0 ? `SCHED|${enabledTimes.join(",")}` : "SCHED|NONE";
  console.log(`[UART TX -> STM32] ${uartLine}`);
});

/* 3. Watch commands/STATION_01/fill -> simulate refill cycle */
let isSimulatingFill = false;
onValue(ref(db, `commands/${DEVICE_ID}/fill`), async (snapshot) => {
  if (snapshot.val() !== true || isSimulatingFill) return;

  console.log("[UART TX -> STM32] FILL|1");
  await set(ref(db, `commands/${DEVICE_ID}/fill`), false);

  // Match real STM32 behavior: ignore FILL|1 when water is already OK
  if (currentWaterOk) {
    console.log("[SIM] Ignored FILL|1 because water_ok is already true.");
    return;
  }

  isSimulatingFill = true;
  await update(ref(db, `devices/${DEVICE_ID}`), { water_filling: true });
  console.log("[SIM] Water filling started...");

  setTimeout(async () => {
    currentWaterOk = true;
    await update(ref(db, `devices/${DEVICE_ID}`), {
      water_ok: true,
      water_filling: false,
    });
    console.log("[SIM] Water full! (water_ok: true, water_filling: false)");
    isSimulatingFill = false;
  }, FILL_DURATION_MS);
});

/* 4. Interactive CLI to simulate STM32 UART events */
const rl = readline.createInterface({ input: process.stdin, output: process.stdout });

function printHelp() {
  console.log(`
Commands:
  taken <HH:MM>   -> Simulate DOSE|TAKEN_ON_TIME|<HH:MM> + STATE|CONFIRMED (resets to IDLE in 2 s)
  missed <HH:MM>  -> Simulate DOSE|MISSED|<HH:MM> + STATE|MISSED (resets to IDLE in 2 s)
  water <0|1>     -> Simulate WATER|0 (low) or WATER|1 (ok)
  alarm           -> Simulate STATE|ALARM_DUE
  idle            -> Simulate STATE|IDLE
  heartbeat       -> Send heartbeat immediately
  help            -> Show commands
  exit            -> Stop simulator
`);
}

rl.on("line", async (input) => {
  const [cmd, arg] = input.trim().split(/\s+/);
  const { date, iso } = getBangkokDateTime();

  try {
    if (cmd === "taken" && arg) {
      await push(ref(db, `dose_logs/${DEVICE_ID}`), {
        date,
        scheduled_time: arg,
        actual_timestamp: iso,
        status: "TAKEN_ON_TIME",
      });
      await update(ref(db, `devices/${DEVICE_ID}`), { alarm_state: "CONFIRMED", last_seen: iso });
      console.log(`[UART RX <- STM32] DOSE|TAKEN_ON_TIME|${arg}`);
      scheduleIdleReset();
    } else if (cmd === "missed" && arg) {
      await push(ref(db, `dose_logs/${DEVICE_ID}`), {
        date,
        scheduled_time: arg,
        actual_timestamp: "",
        status: "MISSED",
      });
      await update(ref(db, `devices/${DEVICE_ID}`), { alarm_state: "MISSED", last_seen: iso });
      console.log(`[UART RX <- STM32] DOSE|MISSED|${arg}`);
      scheduleIdleReset();
    } else if (cmd === "water" && (arg === "0" || arg === "1")) {
      const waterOk = arg === "1";
      currentWaterOk = waterOk;
      await update(ref(db, `devices/${DEVICE_ID}`), { water_ok: waterOk, last_seen: iso });
      console.log(`[UART RX <- STM32] WATER|${arg} (water_ok: ${waterOk})`);
    } else if (cmd === "alarm") {
      if (resultHoldTimer) clearTimeout(resultHoldTimer);
      await update(ref(db, `devices/${DEVICE_ID}`), { alarm_state: "ALARM_DUE", last_seen: iso });
      console.log("[UART RX <- STM32] STATE|ALARM_DUE");
    } else if (cmd === "idle") {
      if (resultHoldTimer) clearTimeout(resultHoldTimer);
      await update(ref(db, `devices/${DEVICE_ID}`), { alarm_state: "IDLE", last_seen: iso });
      console.log("[UART RX <- STM32] STATE|IDLE");
    } else if (cmd === "heartbeat") {
      await sendHeartbeat();
    } else if (cmd === "help") {
      printHelp();
    } else if (cmd === "exit" || cmd === "quit") {
      process.exit(0);
    } else if (cmd) {
      console.log('Unknown command. Type "help" to see available commands.');
    }
  } catch (err) {
    console.error("[ERROR]", err.message);
  }
});

// Boot sequence (matches contract: TIME -> SCHED -> SYNC + Heartbeat)
const boot = getBangkokDateTime();
console.log(`=== NodeMCU Simulator Started (${DEVICE_ID}) ===`);
console.log(`[UART TX -> STM32] TIME|${boot.time}`);
console.log("[UART TX -> STM32] SYNC");
printHelp();
await sendHeartbeat();
setInterval(sendHeartbeat, HEARTBEAT_MS);
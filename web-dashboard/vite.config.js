import { defineConfig } from "vite";
import { fileURLToPath } from "node:url";

// index.html อยู่ใน src/ แต่ไฟล์ .env อยู่ที่ web-dashboard/
export default defineConfig({
  root: fileURLToPath(new URL("./src", import.meta.url)),
  envDir: fileURLToPath(new URL(".", import.meta.url)),
  build: {
    outDir: fileURLToPath(new URL("./dist", import.meta.url)),
    emptyOutDir: true,
  },
});

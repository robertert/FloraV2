import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

/* base "./": panel dziala pod dowolna sciezka (/panel/, /panel2/), bez
 * przebudowy. Trasy sa w #hash, wiec Caddy nie potrzebuje try_files. */
export default defineConfig({
  base: "./",
  plugins: [react()],
  /* ~600 kB, z czego wiekszosc to mqtt.js; panel ladowany raz, gzip ~190 kB. */
  build: { chunkSizeWarningLimit: 800 },
});

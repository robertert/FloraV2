/**
 * Wiek danych. Tematy "live" (strumien okresowy) uznajemy za ciche po ~3
 * okresach publikacji (hub_telemetry.c, head_slow.c). Tematy "state"
 * (retain, po zdarzeniu) nigdy nie sa "ciche" - tam cisza jest normalna.
 */
export const LIVE_DEFAULT_S = 15;
export const LIVE_LIMIT_S: Readonly<Record<string, number>> = {
  "tele/sys": 20,      // co 5 s
  "tele/mast": 20,     // co 5 s albo przy zmianie
  "head/status": 20,   // co 5 s
  "head/weather": 40,  // co 10 s
  "head/link": 10,     // co 2 s
};

export const liveLimit = (topic: string): number => LIVE_LIMIT_S[topic] ?? LIVE_DEFAULT_S;

/** Tematy stanu (retain, przy polaczeniu, po zdarzeniu) - cisza jest normalna. */
const STATE_TOPICS = new Set([
  "head/mag_cal", "head/level_cal", "head/hello", "head/boot", "head/ota",
  "tele/ota", "tele/boot", "tele/track_cal", "tele/wheel_cal", "tele/sleep", "tele/pid",
]);
export const isStateTopic = (topic: string): boolean =>
  topic.startsWith("config") || STATE_TOPICS.has(topic);

/** Czy temat przyszedl i nie przekroczyl swojego limitu. */
export function isFresh(lastSeen: Readonly<Record<string, number>>, topic: string, now: number): boolean {
  const t = lastSeen[topic];
  return t !== undefined && (now - t) / 1000 <= liveLimit(topic);
}

/** Byl, ale ucichl - roznica wobec "nigdy nie przyszedl" (np. brak czujnika). */
export function isSilent(lastSeen: Readonly<Record<string, number>>, topic: string, now: number): boolean {
  const t = lastSeen[topic];
  return t !== undefined && (now - t) / 1000 > liveLimit(topic);
}

export function agoText(s: number): string {
  if (s < 1) return "teraz";
  if (s < 120) return s.toFixed(0) + " s";
  if (s < 7200) return (s / 60).toFixed(0) + " min";
  return (s / 3600).toFixed(0) + " h";
}

/** Tlo mapy: plik i dopasowanie w telefonie, osobno dla kazdego robota. */
import { applyAlign, toScreen, type Align, type Backdrop, type PlaneRect, type View as MapView } from "@flora/core";
import { File, Paths } from "expo-file-system";
import { Image } from "react-native";
import { useStore } from "zustand";
import { createStore } from "zustand/vanilla";
import { useSession } from "./flora";

type All = Record<string, Backdrop & { hidden?: boolean }>;
const META = "backdrop.json";
/** Katalog apki zmienia sie po aktualizacji, dlatego w meta jest sama nazwa pliku. */
const doc = (name: string) => new File(Paths.document, name);

function load(): All {
  try { return doc(META).exists ? JSON.parse(doc(META).textSync()) as All : {}; } catch { return {}; }
}
const store = createStore<{ all: All }>()(() => ({ all: load() }));

async function put(base: string, b: All[string] | null): Promise<void> {
  const all = { ...store.getState().all }, old = all[base];
  if (b) all[base] = b; else delete all[base];
  await doc(META).write(JSON.stringify(all));
  store.setState({ all });
  if (old && old.file !== b?.file) { try { doc(old.file).delete(); } catch { /* juz go nie ma */ } }
}

export function useBackdrop() {
  const base = useSession().account?.base ?? "";
  const b = useStore(store, (s) => s.all[base]);
  return {
    backdrop: b,
    hide: (hidden: boolean) => (b ? put(base, { ...b, hidden }) : Promise.resolve()),
    remove: () => put(base, null),
    /** from = adres do pobrania albo plik z galerii. */
    save: async (next: Omit<Backdrop, "file">, from: string) => {
      const file = doc(`tlo-${Date.now()}.jpg`);
      if (/^https:/.test(from)) await File.downloadFileAsync(from, file);
      else await new File(from).copy(file);
      await put(base, { ...next, file: file.name });
    },
  };
}
export const backdropUri = (b: Backdrop) => doc(b.file).uri;

/** Bazowy rozmiar warstwy; powieksza ja transform, a nie uklad (i pamiec). */
const BASE = 1000;
const IDENTITY: Align = { c: 1, s: 0, tx: 0, ty: 0 };

/** Zdjecie zajmujace `rect` swojej plaszczyzny, narysowane w widoku mapy. */
export function PlaneImage({ uri, rect, align = IDENTITY, v, w, h, opacity = 1, onLoad, onError }: {
  uri: string; rect: PlaneRect; align?: Align; v: MapView; w: number; h: number; opacity?: number;
  onLoad?: () => void; onError?: () => void;
}) {
  const iw = rect[3] - rect[1], ih = rect[2] - rect[0], k = BASE / Math.max(iw, ih);
  const mid = applyAlign(align, { x: (rect[0] + rect[2]) / 2, y: (rect[1] + rect[3]) / 2 });
  const [x, y] = toScreen(v, w, h, mid.x, mid.y);
  const W = iw * k, H = ih * k;
  return (
    <Image source={{ uri }} fadeDuration={0} resizeMode="stretch" onLoad={onLoad} onError={onError} accessible={false}
           style={{ position: "absolute", left: 0, top: 0, width: W, height: H, opacity, transform: [
             { translateX: x - W / 2 }, { translateY: y - H / 2 },
             /* obrot mapy rosnie w lewo, w stylach w prawo */
             { rotate: `${-Math.atan2(align.s, align.c)}rad` },
             { scale: Math.hypot(align.c, align.s) * v.ppm / k },
           ] }} />
  );
}

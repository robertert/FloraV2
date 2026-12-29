/** Dopasowanie zdjecia z gory do mapy: celownik na miejscu palika, dla co najmniej dwoch palikow. */
import {
  backdropAlign, gestureView, inPoland, markOrder, orthoRect, orthoUrl, scaleRatio, toMap, toScreen, distText,
  type Backdrop, type GeoAnchor, type PlaneRect, type Pt, type View as MapView,
} from "@flora/core";
import { router } from "expo-router";
import * as Haptics from "expo-haptics";
import * as ImagePicker from "expo-image-picker";
import { useEffect, useMemo, useRef, useState } from "react";
import { ActivityIndicator, Alert, PanResponder, Pressable, View, type GestureResponderEvent } from "react-native";
import { useSafeAreaInsets } from "react-native-safe-area-context";
import Svg, { Circle, G, Path, Rect, Text as SvgText } from "react-native-svg";
import { PlaneImage, backdropUri, useBackdrop } from "../../../backdrop";
import { flora, useRobot } from "../../../flora";
import { Icon } from "../../../icons";
import { useTheme } from "../../../theme";
import { BackTitle, Btn, Card, Screen, Txt, comma, useBottom } from "../../../ui";

/** Najdalszy widok przy szukaniu domu: ekran na ok. 4 km. */
const PPM_MIN = 0.0001;
/** Szerokosc wlasnego zdjecia na jego plaszczyznie; skala i tak wyjdzie z palikow. */
const PHOTO_MM = 20_000;
const FALLBACK: GeoAnchor = { lat: 52.069, lon: 19.48 };   /* srodek Polski */
/** Blad celowania na zdjeciu, do ostrzezenia o krotkiej bazie. */
const AIM_MM = 300;

type Source = Pick<Backdrop, "kind" | "anchor"> & { uri?: string; rect?: PlaneRect };
type Marks = Record<string, Pt>;

export default function Tlo() {
  const { backdrop } = useBackdrop();
  const nav = useRobot((s) => s.data["config_nav"]);
  const [src, setSrc] = useState<Source | null>(null);
  const [busy, setBusy] = useState(false);
  const c = useTheme();
  const enough = Object.keys(flora.map.tags).length >= 2;

  if (src) return <Match src={src} start={src.uri && src.uri === (backdrop && backdropUri(backdrop)) ? backdrop!.marks
    : src.kind === "ortho" && backdrop?.kind === "ortho" ? backdrop.marks : {}} />;

  const ortho = () => {
    const site = typeof nav?.site_lat === "number" && typeof nav.site_lon === "number" ? { lat: nav.site_lat, lon: nav.site_lon } : null;
    /* Zapisane miejsca palikow sa wzgledem starej kotwicy, wiec ona zostaje. */
    const anchor = (backdrop?.kind === "ortho" && backdrop.anchor) || (site && inPoland(site) ? site : FALLBACK);
    setSrc({ kind: "ortho", anchor });
  };
  const photo = async () => {
    setBusy(true);
    try {
      const r = await ImagePicker.launchImageLibraryAsync({ mediaTypes: ["images"], quality: 0.9 });
      const a = r.canceled ? undefined : r.assets[0];
      if (a) {
        const hw = PHOTO_MM / 2, hh = hw * a.height / a.width;
        setSrc({ kind: "photo", uri: a.uri, rect: [-hh, -hw, hh, hw] });
      }
    } catch { Alert.alert("Nie udało się", "Nie mogę otworzyć tego zdjęcia."); }
    setBusy(false);
  };

  return (
    <Screen>
      <BackTitle>Zdjęcie pod mapą</BackTitle>
      {!enough ? (
        <Card style={{ gap: 12 }}>
          <Txt>Zdjęcie dopasowuje się do palików, więc najpierw zapisz co najmniej dwa. Najlepiej daleko od siebie.</Txt>
          <Btn label="Dodaj paliki" onPress={() => router.replace("/paliki")} />
        </Card>
      ) : (
        <>
          <Card style={{ gap: 12 }}>
            <Txt size={20} weight="700">Zdjęcie lotnicze</Txt>
            <Txt size={15} color={c.muted}>Z Geoportalu, tylko Polska. Położenie oglądanego miejsca trafia do geoportal.gov.pl.</Txt>
            <Btn label="Znajdź mój ogród" onPress={ortho} />
          </Card>
          <Card style={{ gap: 12 }}>
            <Txt size={20} weight="700">Własne zdjęcie</Txt>
            <Txt size={15} color={c.muted}>Z drona albo z okna, możliwie prosto z góry. Lepsze w małym ogrodzie.</Txt>
            <Btn kind="tint" label="Wybierz zdjęcie" busy={busy} onPress={() => void photo()} />
          </Card>
          {backdrop ? <Btn kind="tint" label="Popraw obecne dopasowanie" onPress={() =>
            setSrc({ kind: backdrop.kind, anchor: backdrop.anchor, ...(backdrop.kind === "photo" ? { uri: backdropUri(backdrop), rect: backdrop.rect } : {}) })} /> : null}
          <Txt size={13} color={c.muted} style={{ marginHorizontal: 6 }}>Zdjęcie jest tylko tłem. Robot jeździ według palików i czujników.</Txt>
        </>)}
    </Screen>
  );
}

interface Tile { rect: PlaneRect; uri: string; ready: boolean }

function Match({ src, start }: { src: Source; start: Marks }) {
  const c = useTheme();
  const { top } = useSafeAreaInsets();
  const { content } = useBottom();
  const { save } = useBackdrop();
  const tags = flora.map.tags;
  const order = useMemo(() => markOrder(tags), []);
  const [marks, setMarks] = useState<Marks>(start);
  const [active, setActive] = useState(order.find((id) => !start[id]) ?? order[0]!);
  const [size, setSize] = useState({ w: 0, h: 0 });
  const [view, setView] = useState<MapView | null>(null);
  const [tiles, setTiles] = useState<Tile[]>([]);
  const [failed, setFailed] = useState(false);
  const [busy, setBusy] = useState(false);
  const { w, h } = size;

  /* Wlasne zdjecie cale na ekranie, lotnicze od okolicy domu albo od znanych palikow. */
  if (!view && w > 0) {
    const known = Object.values(start);
    if (src.rect) setView({ cx: 0, cy: 0, ppm: Math.min(w / (src.rect[3] - src.rect[1]), h / (src.rect[2] - src.rect[0])) });
    else if (known.length) setView({ cx: known[0]!.x, cy: known[0]!.y, ppm: w / 40_000 });
    else setView({ cx: 0, cy: 0, ppm: w / 600_000 });
  }

  const cur = useRef({ v: view, w, h });
  cur.current = { v: view, w, h };
  const pan = useMemo(() => {
    let base: { v: MapView; from: [number, number][] } | null = null;
    const touches = (e: GestureResponderEvent) => e.nativeEvent.touches.slice(0, 2).map((t): [number, number] => [t.pageX, t.pageY]);
    return PanResponder.create({
      onStartShouldSetPanResponder: () => true,
      onMoveShouldSetPanResponder: () => true,
      onPanResponderGrant: () => { base = null; },
      onPanResponderMove: (e) => {
        const now = cur.current, to = touches(e);
        if (!now.v || !to.length) return;
        if (!base || base.from.length !== to.length) base = { v: now.v, from: to };
        setView(gestureView(base.v, now.w, now.h, base.from, to, PPM_MIN));
      },
    });
  }, []);

  /* Lotnicze: nowe zdjecie, gdy widok stanie; stare zostaje pod spodem do czasu wczytania. */
  const ortho = src.kind === "ortho";
  useEffect(() => {
    if (!ortho || !view || !w) return;
    const id = setTimeout(() => {
      const pad = 0.25;
      const [x0, y1] = toMap(view, w, h, -w * pad, h * (1 + pad)), [x1, y0] = toMap(view, w, h, w * (1 + pad), -h * pad);
      const rect: PlaneRect = [x0, y0, x1, y1];
      setFailed(false);
      setTiles((t) => [...t.filter((q) => q.ready).slice(-1), { rect, uri: orthoUrl(src.anchor!, rect, 1600), ready: false }]);
    }, 450);
    return () => clearTimeout(id);
  }, [ortho, view, w, h]);
  const loading = ortho && !failed && (!tiles.length || !tiles[tiles.length - 1]!.ready);

  const place = () => {
    if (!view) return;
    const next = { ...marks, [active]: { x: view.cx, y: view.cy } };
    setMarks(next);
    void Haptics.selectionAsync();
    const free = order.find((id) => !next[id]);
    if (free && Object.keys(next).length < 2) setActive(free);
  };
  const count = order.filter((id) => marks[id]).length;
  const ratio = scaleRatio(marks, tags);
  const span = tags[order[0]!] && tags[order[1]!] ? Math.hypot(tags[order[0]!]!.x - tags[order[1]!]!.x, tags[order[0]!]!.y - tags[order[1]!]!.y) : 0;
  const offScale = ortho && ratio !== null && Math.abs(ratio - 1) > 0.15;

  let title = "Najedź na palik " + active, sub = "Przesuń zdjęcie tak, żeby celownik był w miejscu palika.", warn = false;
  if (failed) { title = "Brak zdjęcia"; sub = "Geoportal nie odpowiada albo nie ma internetu. Przesuń widok, żeby spróbować znowu."; warn = true; }
  else if (count >= 2 && offScale) {
    title = "Odległości się nie zgadzają"; warn = true;
    sub = `Na zdjęciu paliki są ${ratio! > 1 ? "bliżej" : "dalej"} od siebie niż na mapie robota (${Math.round(100 * Math.abs(1 / ratio! - 1))}%). Popraw miejsca albo pozycje palików.`;
  } else if (count >= 2) {
    title = "Gotowe do zapisania"; sub = "Możesz jeszcze poprawić palik albo dodać następny.";
    const deg = Math.atan(AIM_MM / span) * 180 / Math.PI;
    if (deg > 4) sub = `Paliki są blisko siebie (${distText(span)}), zdjęcie może być obrócone o kilka stopni.`;
  }

  const store = async () => {
    const used = Object.fromEntries(Object.entries(marks).filter(([id]) => tags[id]));
    if (!backdropAlign({ kind: src.kind, marks: used }, tags)) { Alert.alert("Nie udało się", "Dwa paliki są w tym samym miejscu."); return; }
    const rect = src.rect ?? orthoRect(used);
    setBusy(true);
    try {
      await save({ kind: src.kind, anchor: src.anchor, rect, marks: used }, src.uri ?? orthoUrl(src.anchor!, rect, 2048));
      router.back();
    } catch { Alert.alert("Nie udało się", "Nie mogę zapisać zdjęcia. Sprawdź internet i spróbuj ponownie."); }
    setBusy(false);
  };

  return (
    <View style={{ flex: 1, backgroundColor: c.map }}>
      <View style={{ flex: 1, overflow: "hidden" }} accessible accessibilityLabel="Zdjęcie ogrodu" {...pan.panHandlers}
            onLayout={(e) => { const l = e.nativeEvent.layout; setSize({ w: l.width, h: l.height }); }}>
        {view && src.uri && src.rect ? <PlaneImage uri={src.uri} rect={src.rect} v={view} w={w} h={h} /> : null}
        {view && tiles.map((t) => (
          <PlaneImage key={t.uri} uri={t.uri} rect={t.rect} v={view} w={w} h={h}
                      onLoad={() => setTiles((all) => all.map((q) => (q.uri === t.uri ? { ...q, ready: true } : q)))}
                      onError={() => { setTiles((all) => all.filter((q) => q.uri !== t.uri)); setFailed(true); }} />))}
        {view ? (
          <Svg width={w} height={h} style={{ position: "absolute" }}>
            {order.filter((id) => marks[id]).map((id) => {
              const [x, y] = toScreen(view, w, h, marks[id]!.x, marks[id]!.y);
              return <Stake key={id} x={x} y={y} label={id} />;
            })}
            {[["#FFFFFF", 5], ["#C4261D", 2]].map(([col, sw]) => (
              <G key={col} stroke={col as string} strokeWidth={sw as number} fill="none">
                <Circle cx={w / 2} cy={h / 2} r={18} />
                <Path d={`M${w / 2 - 28} ${h / 2}h20M${w / 2 + 8} ${h / 2}h20M${w / 2} ${h / 2 - 28}v20M${w / 2} ${h / 2 + 8}v20`} />
              </G>))}
          </Svg>) : null}
        {ortho ? <View style={{ position: "absolute", left: 12, bottom: 8 }}><Credit /></View> : null}
      </View>

      <View pointerEvents="box-none" style={{ position: "absolute", top: top + 6, left: 16, right: 16, flexDirection: "row", gap: 10, alignItems: "center" }}>
        <Pressable accessibilityRole="button" accessibilityLabel="Wróć" onPress={() => router.back()}
                   style={{ width: 44, height: 44, borderRadius: 22, alignItems: "center", justifyContent: "center", backgroundColor: c.card }}>
          <Icon name="back" size={22} color={c.ink} />
        </Pressable>
        <View style={{ flex: 1 }} />
        {loading ? <View style={{ height: 44, paddingHorizontal: 14, borderRadius: 22, backgroundColor: c.card, flexDirection: "row", gap: 8, alignItems: "center" }}>
          <ActivityIndicator color={c.green} /><Txt size={14}>Wczytuję</Txt></View> : null}
      </View>

      <View style={{ backgroundColor: c.bg, borderTopLeftRadius: 28, borderTopRightRadius: 28, paddingTop: 16, paddingHorizontal: 16, paddingBottom: content - 6, gap: 12 }}>
        <View style={{ paddingHorizontal: 4, minHeight: 66 }}>
          <Txt size={20} weight="700">{title}</Txt>
          <Txt size={15} color={warn ? c.orange : c.muted}>{comma(sub)}</Txt>
        </View>
        <View style={{ flexDirection: "row", flexWrap: "wrap", gap: 8 }}>
          {order.map((id) => (
            <Pressable key={id} accessibilityRole="radio" accessibilityState={{ selected: id === active }}
                       accessibilityLabel={"Palik " + id + (marks[id] ? ", zaznaczony" : "")}
                       onPress={() => { setActive(id); const p = marks[id]; if (p && view) setView({ ...view, cx: p.x, cy: p.y }); }}
                       style={{ minWidth: 52, height: 44, paddingHorizontal: 12, borderRadius: 14, alignItems: "center", justifyContent: "center",
                                backgroundColor: marks[id] ? c.greenTint : c.card, borderWidth: 2, borderColor: id === active ? c.green : "transparent" }}>
              <Txt weight="600" color={marks[id] ? c.green : c.ink}>{id}</Txt>
            </Pressable>))}
        </View>
        <View style={{ flexDirection: "row", gap: 10 }}>
          <Btn style={{ flex: 1 }} kind={count >= 2 ? "tint" : "primary"} label={"Tu stoi palik " + active} disabled={!view || busy} onPress={place} />
          {count >= 2 ? <Btn style={{ flex: 1 }} label="Zapisz" busy={busy} onPress={() => void store()} /> : null}
        </View>
      </View>
    </View>
  );
}

function Stake({ x, y, label }: { x: number; y: number; label: string }) {
  return (
    <G>
      <Rect x={x - 8} y={y - 8} width={16} height={16} rx={3} fill="#14201A" stroke="#FFFFFF" strokeWidth={2} />
      <SvgText x={x + 14} y={y + 5} fontSize={14} fontWeight="700" fill="#14201A" stroke="#FFFFFF" strokeWidth={3}>{label}</SvgText>
      <SvgText x={x + 14} y={y + 5} fontSize={14} fontWeight="700" fill="#14201A">{label}</SvgText>
    </G>
  );
}

export function Credit() {
  return <View style={{ backgroundColor: "#FFFFFFCC", borderRadius: 6, paddingHorizontal: 6, paddingVertical: 1 }}>
    <Txt size={11} color="#14201A">Zdjęcie: Geoportal (GUGiK)</Txt></View>;
}

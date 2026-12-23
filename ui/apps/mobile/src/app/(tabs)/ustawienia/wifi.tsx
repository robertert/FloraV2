/** Zmiana WiFi robota: bryla i glowica jedna operacja (core/wifi.ts). */
import {
  changeWifi, failText, headWifi, netFailText, scanWifi, signalText, wifiProblem,
  type ScanResult, type WifiPhase, type WifiResult,
} from "@flora/core";
import { useNavigation } from "expo-router";
import { useEffect, useRef, useState } from "react";
import { ActivityIndicator, Alert, Pressable, View } from "react-native";
import { flora, isOnline, useSnapshot } from "../../../flora";
import { Icon } from "../../../icons";
import { useTheme } from "../../../theme";
import { BackTitle, Btn, Card, Field, Group, Row, Screen, Txt } from "../../../ui";

const STEPS: { id: WifiPhase; label: string }[] = [
  { id: "save", label: "Zapisuję nową sieć w robocie" },
  { id: "reboot", label: "Uruchamiam robota ponownie" },
  { id: "wait", label: "Czekam, aż wróci. To może potrwać do 4 minut" },
];

function summary(r: WifiResult, ssid: string): { good: boolean; title: string; text: string } {
  if (r.ok) {
    const h = r.head;
    const head = h === null ? "Głowica nie była zmieniana, została w starej sieci."
      : h === "missing" ? "Głowica jeszcze nie wróciła. Sprawdź za kilka minut, czy jest online."
      : h.src !== "nvs" ? `Głowica została w sieci ${h.ssid}: ${netFailText(h)}.` : "";
    return { good: !head, title: `Robot jest w sieci ${r.hub.ssid}`, text: head };
  }
  if (r.why === "fallback") return { good: false, title: `Robot wrócił do sieci ${r.hub.ssid}`,
    text: `Nie połączył się z ${ssid}: ${netFailText(r.hub)}. Popraw dane i spróbuj ponownie.` };
  if (r.why === "missing") return { good: false, title: "Robot jeszcze nie wrócił",
    text: "Sam próbuje dalej i wraca do ostatniej działającej sieci. Jeśli nie pojawi się w ciągu kilku minut, wyłącz go i włącz." };
  return { good: false, title: "Nie zmieniono sieci", text: `${r.unit === "head" ? "Głowica" : "Robot"}: ${failText(r.r)}. `
    + (r.saved ? "Część danych jest już zapisana, więc spróbuj ponownie przed restartem robota." : "Nic nie zostało zapisane.") };
}

/** Sieci, ktore widzi robot; ostatni wiersz to reczne wpisanie nazwy. */
function Networks({ scan, current, onPick, onManual, onRescan }: {
  scan: ScanResult | null; current?: string; onPick: (ssid: string) => void; onManual: () => void; onRescan: () => void;
}) {
  const c = useTheme();
  const aps = scan?.ok ? scan.aps : [];
  const note = !scan || (scan.ok && aps.length) ? null
    : scan.ok ? "Robot nie widzi żadnej sieci 2,4 GHz."
    : scan.why === "old" ? "Ta wersja oprogramowania robota nie umie szukać sieci. Wpisz nazwę ręcznie albo zaktualizuj robota."
    : "Nie udało się wyszukać sieci. Robot nie może tego robić podczas jazdy ani aktualizacji.";
  return (
    <>
      <Group title="Sieci w zasięgu robota">
        {scan ? null : <Row title="Szukam sieci..."><ActivityIndicator color={c.green} /></Row>}
        {aps.map((a) => (
          <Pressable key={a.ssid} accessibilityRole="button" accessibilityLabel={a.ssid} disabled={!a.ok} accessibilityState={{ disabled: !a.ok }}
                     onPress={() => onPick(a.ssid)} style={({ pressed }) => ({ opacity: !a.ok ? 0.45 : pressed ? 0.6 : 1 })}>
            <Row title={a.ssid} sub={!a.ok ? "Nieobsługiwana: bez hasła albo z innym logowaniem"
              : signalText(a.rssi) + (a.ssid === current ? ", obecna sieć" : "")}>
              {a.ok ? <Icon name="right" size={20} color={c.muted} /> : null}
            </Row>
          </Pressable>
        ))}
        <Pressable accessibilityRole="button" accessibilityLabel="Wpisz nazwę ręcznie" onPress={onManual} style={({ pressed }) => ({ opacity: pressed ? 0.6 : 1 })}>
          <Row title="Wpisz nazwę ręcznie" sub="Np. gdy sieć jest ukryta" last><Icon name="right" size={20} color={c.muted} /></Row>
        </Pressable>
      </Group>
      {note ? <Txt size={15} color={c.muted}>{note}</Txt> : null}
      {scan && !(!scan.ok && scan.why === "old") ? <Btn kind="tint" label="Szukaj ponownie" onPress={onRescan} /> : null}
    </>
  );
}

export default function Wifi() {
  const c = useTheme();
  const s = useSnapshot(500);
  const nav = useNavigation();
  const [ssid, setSsid] = useState(""), [pass, setPass] = useState("");
  const [err, setErr] = useState("");
  const [phase, setPhase] = useState<WifiPhase | null>(null);
  const [result, setResult] = useState<WifiResult | null>(null);
  const lock = useRef(false);
  const [mode, setMode] = useState<"list" | "picked" | "manual">("list");
  const [scan, setScan] = useState<ScanResult | null>(null);
  const [round, setRound] = useState(0);
  const net = s.data["net"], head = headWifi(s), online = isOnline(s);

  /* Zapis i restart to jedna operacja - wyjscie w srodku zgubiloby wynik. */
  useEffect(() => { nav.setOptions({ gestureEnabled: phase === null }); }, [nav, phase]);

  const go = async () => {
    const e = wifiProblem(ssid, pass);
    setErr(e ?? "");
    if (e || lock.current) return;
    lock.current = true;
    const yes = await new Promise<boolean>((res) => Alert.alert(`Przełączyć robota do sieci ${ssid}?`,
      "Robot zatrzyma się i uruchomi ponownie."
      + (head === "offline" ? " Głowica jest offline, więc zostanie w starej sieci." : ""),
      [{ text: "Anuluj", style: "cancel", onPress: () => res(false) }, { text: "Przełącz", onPress: () => res(true) }]));
    if (yes) {
      setResult(null);
      const r = await changeWifi(flora.conn, flora.store, ssid, pass, setPhase);
      setPhase(null); setResult(r);
      if (r.ok) setPass("");
    }
    lock.current = false;
  };

  const block = !net ? "Robot ma starsze oprogramowanie, które po złym haśle mogłoby zostać bez sieci. Najpierw go zaktualizuj."
    : head === "old" ? "Głowica ma starsze oprogramowanie, które po złym haśle mogłoby zostać bez sieci. Najpierw ją zaktualizuj."
    : null;
  const listing = online && !block && !phase && !result?.ok && mode === "list";
  useEffect(() => {
    if (!listing) return;
    let live = true;
    setScan(null);
    void scanWifi(flora.conn).then((r) => { if (live) setScan(r); });
    return () => { live = false; };
  }, [listing, round]);
  const pick = (name: string, m: typeof mode) => { setSsid(name); setPass(""); setErr(""); setMode(m); };

  const at = STEPS.findIndex((x) => x.id === phase);
  const res = result ? summary(result, ssid) : null;

  return (
    <Screen>
      {phase ? <Txt size={22} weight="700" style={{ minHeight: 44, lineHeight: 44 }}>Sieć WiFi</Txt> : <BackTitle>Sieć WiFi</BackTitle>}
      {phase ? (
        <Card style={{ gap: 14 }}>
          {STEPS.map((x, i) => (
            <View key={x.id} style={{ flexDirection: "row", alignItems: "center", gap: 12, opacity: i > at ? 0.45 : 1 }}>
              <View style={{ width: 24, height: 24, alignItems: "center", justifyContent: "center" }}>
                {i < at ? <Icon name="ok" color={c.green} /> : i === at ? <ActivityIndicator color={c.green} /> : null}
              </View>
              <Txt style={{ flex: 1 }}>{x.label}</Txt>
            </View>
          ))}
          <Txt size={14} color={c.muted}>Nie wyłączaj robota i zostaw apkę otwartą.</Txt>
        </Card>
      ) : (
        <>
          {res ? (
            <Card style={{ gap: 6 }}>
              <Txt size={17} weight="600" color={res.good ? c.green : c.red}>{res.title}</Txt>
              {res.text ? <Txt size={15}>{res.text}</Txt> : null}
            </Card>
          ) : net ? <Txt size={15} color={c.muted}>Teraz robot jest w sieci {net.ssid}.</Txt> : null}
          {!online || block ? <Card><Txt size={15}>{online ? block : "Robot jest offline."}</Txt></Card> : result?.ok ? null
          : mode === "list" ? (
            <Networks scan={scan} current={net?.ssid} onPick={(v) => pick(v, "picked")} onManual={() => pick("", "manual")}
                      onRescan={() => setRound((n) => n + 1)} />
          ) : (
            <>
              {mode === "manual" ? <Field label="Nazwa sieci" value={ssid} onChangeText={(v) => { setSsid(v); setErr(""); }} />
                : <Group title="Wybrana sieć"><Row title={ssid} last /></Group>}
              <Field label="Hasło" autoFocus={mode === "picked"} value={pass} onChangeText={(v) => { setPass(v); setErr(""); }} secureTextEntry
                     textContentType="none" autoComplete="off" returnKeyType="go" onSubmitEditing={() => void go()} />
              <Txt size={14} color={c.muted}>Sieć 2,4 GHz z hasłem i dostępem do internetu. Jeśli się nie uda, robot wróci do obecnej.</Txt>
              {err ? <Txt size={15} weight="500" color={c.red}>{err}</Txt> : null}
              <Btn label="Przełącz robota" disabled={!online || !ssid || !pass} onPress={() => void go()} />
              <Btn kind="tint" label="Wybierz inną sieć" onPress={() => pick("", "list")} />
            </>
          )}
        </>
      )}
    </Screen>
  );
}

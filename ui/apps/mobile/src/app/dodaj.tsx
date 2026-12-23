/**
 * Dodanie robota i zmiana jego WiFi przez Bluetooth: kod z naklejki,
 * polaczenie, wybor sieci, przejscie na serwer. Parametry s i k (numer i kod)
 * daje naklejka otwarta aparatem iPhone'a albo ekran sieci w Ustawieniach.
 */
import {
  bleInfo, bleJoin, bleLogin, bleScan, labelProblem, parseLabel, robotBase, wifiFailText, wifiProblem,
  type BleInfo, type BleJoinPhase, type Label, type ScanResult,
} from "@flora/core";
import { CameraView, useCameraPermissions } from "expo-camera";
import { useKeepAwake } from "expo-keep-awake";
import { router, useLocalSearchParams, useNavigation } from "expo-router";
import { useCallback, useEffect, useRef, useState } from "react";
import { ActivityIndicator, Linking, View } from "react-native";
import { BleError, bleAvailable, connectRobot, type BleFail, type BleRobot } from "../ble";
import { DEFAULT_ACCOUNT, logIn, rememberCode, useSession } from "../flora";
import { Icon } from "../icons";
import { Networks } from "../Networks";
import { useTheme } from "../theme";
import { BackTitle, Btn, Card, Field, Group, Row, Screen, Txt } from "../ui";

type Step = "code" | "connect" | "have" | "wifi" | "join" | "login" | "done" | "service";

const FAIL: Record<BleFail, { title: string; text: string }> = {
  off: { title: "Bluetooth jest wyłączony", text: "Włącz go w Centrum sterowania i spróbuj ponownie." },
  denied: { title: "Apka nie ma zgody na Bluetooth", text: "Włącz Bluetooth dla Flory w Ustawieniach iPhone'a." },
  unsupported: { title: "Bluetooth jest tu niedostępny", text: "Dodawanie robota działa w apce z TestFlight, nie w Expo Go ani w symulatorze." },
  notfound: { title: "Nie widzę robota", text: "Podejdź bliżej i sprawdź, czy dioda miga na niebiesko. Jeśli nie, przytrzymaj przycisk BOOT przez 5 sekund i puść." },
  code: { title: "Nie udało się sparować", text: "Sprawdź kod parowania i spróbuj ponownie." },
  link: { title: "Połączenie się zerwało", text: "Stań bliżej robota i spróbuj ponownie." },
};
const JOIN: { id: BleJoinPhase; label: string }[] = [
  { id: "wifi", label: "Łączę robota z siecią" },
  { id: "server", label: "Czekam, aż robot połączy się z serwerem" },
];

function Scanner({ onLabel, onManual }: { onLabel: (l: Label) => void; onManual: () => void }) {
  const c = useTheme();
  const [perm, ask] = useCameraPermissions();
  const [bad, setBad] = useState(false);
  const used = useRef(false);
  useEffect(() => { if (perm && !perm.granted && perm.canAskAgain) void ask(); }, [perm, ask]);
  return (
    <>
      <Txt color={c.muted}>Zeskanuj kod z naklejki na robocie.</Txt>
      <View style={{ height: 320, borderRadius: 22, overflow: "hidden", backgroundColor: c.card, alignItems: "center", justifyContent: "center" }}>
        {perm?.granted ? (
          <CameraView style={{ width: "100%", height: "100%" }} barcodeScannerSettings={{ barcodeTypes: ["qr"] }}
                      onBarcodeScanned={({ data }) => {
                        if (used.current) return;
                        const l = parseLabel(data);
                        if (l) { used.current = true; onLabel(l); } else setBad(true);
                      }} />
        ) : perm && !perm.canAskAgain ? (
          <View style={{ padding: 20, gap: 12 }}>
            <Txt style={{ textAlign: "center" }}>Apka nie ma zgody na aparat.</Txt>
            <Btn small kind="tint" label="Otwórz Ustawienia" onPress={() => void Linking.openSettings()} />
          </View>
        ) : null}
      </View>
      {bad ? <Txt size={15} weight="500" color={c.red}>To nie jest kod z naklejki robota.</Txt> : null}
      <Btn kind="tint" label="Wpisz kod ręcznie" onPress={onManual} />
    </>
  );
}

function Waiting({ title, text }: { title: string; text?: string }) {
  const c = useTheme();
  return (
    <Card style={{ alignItems: "center", gap: 12, paddingVertical: 30 }}>
      <ActivityIndicator size="large" color={c.green} />
      <Txt size={17} weight="600">{title}</Txt>
      {text ? <Txt size={15} color={c.muted} style={{ textAlign: "center" }}>{text}</Txt> : null}
    </Card>
  );
}

export default function Dodaj() {
  useKeepAwake();
  const c = useTheme();
  const nav = useNavigation();
  const { account } = useSession();
  const { s, k } = useLocalSearchParams<{ s?: string; k?: string }>();
  const given: Label = { serial: (s ?? "").toLowerCase(), code: k ?? "" };

  const [label, setLabel] = useState(given);
  const [manual, setManual] = useState(!!s);
  const [step, setStep] = useState<Step>(labelProblem(given) ? "code" : "connect");
  const [fail, setFail] = useState<BleFail | null>(null);
  const [err, setErr] = useState("");
  const [info, setInfo] = useState<BleInfo | null>(null);
  const [scan, setScan] = useState<ScanResult | null>(null);
  const [ssid, setSsid] = useState(""), [pass, setPass] = useState("");
  const [mode, setMode] = useState<"list" | "picked" | "manual">("list");
  const [phase, setPhase] = useState<BleJoinPhase>("wifi");
  const robot = useRef<BleRobot | null>(null);
  const live = useRef(true);
  const busy = useRef(false);

  const close = useCallback(() => { robot.current?.close(); robot.current = null; }, []);
  useEffect(() => { live.current = true; return () => { live.current = false; close(); }; }, [close]);
  /* Wyjscie w srodku zmiany sieci zgubiloby wynik. */
  const locked = step === "join" || step === "login";
  useEffect(() => { nav.setOptions({ gestureEnabled: !locked }); }, [nav, locked]);

  /** Jedna operacja naraz; zerwane polaczenie prowadzi do ponownego laczenia. */
  const run = async (f: () => Promise<void>) => {
    if (busy.current) return;
    busy.current = true;
    try { await f(); } catch (e) {
      close();
      if (live.current) { setFail(e instanceof BleError ? e.why : "link"); setStep("connect"); }
    } finally { busy.current = false; }
  };

  const search = async (r: BleRobot) => {
    setScan(null);
    const x = await bleScan(r);
    if (live.current) setScan(x);
  };
  const toWifi = async (r: BleRobot) => { setMode("list"); setPass(""); setErr(""); setStep("wifi"); await search(r); };

  const connect = (l: Label) => run(async () => {
    setFail(null); setStep("connect");
    close();
    const r = await connectRobot(l.serial, l.code, () => !live.current);
    robot.current = r;
    const i = await bleInfo(r);
    if (!live.current) return;
    setInfo(i);
    if (i.server) setStep("have"); else await toWifi(r);
  });
  const auto = useRef(step === "connect");
  useEffect(() => { if (auto.current) { auto.current = false; void connect(label); } });

  /** Robot jest na serwerze - teraz telefon. */
  const finish = (r: BleRobot) => run(async () => {
    setErr(""); setStep("login");
    const base = robotBase(label.serial);
    if (account?.base === base) await rememberCode(label.code);
    else {
      const l = await bleLogin(r);
      if (!live.current) return;
      if (!l) { close(); setStep("service"); return; }
      const e = await logIn({ url: DEFAULT_ACCOUNT.url, base, ...l, code: label.code });
      if (!live.current) return;
      if (e) { setErr(e); setStep("have"); return; }
    }
    close(); setStep("done");
  });

  const join = async () => {
    const e = wifiProblem(ssid, pass), r = robot.current;
    setErr(e ?? "");
    if (e || !r) return;
    let ok = false;
    setPhase("wifi"); setStep("join");
    /* Przy nazwie wpisanej recznie skan moze jeszcze trwac. */
    while (busy.current) await new Promise((res) => setTimeout(res, 100));
    await run(async () => {
      const x = await bleJoin(r, ssid, pass, setPhase);
      if (!live.current) return;
      if (x.ok) { ok = true; setInfo(x.info); return; }
      setErr(x.why === "wifi" ? `Robot nie połączył się z ${ssid}: ${wifiFailText(x.info.fail)}.`
        : x.why === "server" ? `Robot jest w sieci ${ssid}, ale nie widzi serwera. Sprawdź, czy ta sieć ma internet.`
        : x.why === "busy" ? "Robot jest teraz zajęty. Spróbuj za chwilę."
        : x.why === "timeout" ? "Robot nie odpowiedział na czas. Spróbuj ponownie."
        : "Robot nie przyjął tej nazwy albo hasła.");
      setStep("wifi");
    });
    if (ok) await finish(r);
  };

  const submit = () => {
    const l = { serial: label.serial.trim().toLowerCase(), code: label.code.trim() };
    const e = labelProblem(l);
    setErr(e ?? "");
    if (!e) { setLabel(l); void connect(l); }
  };
  const pick = (name: string, m: typeof mode) => { setSsid(name); setPass(""); setErr(""); setMode(m); };
  const error = err ? <Txt size={15} weight="500" color={c.red}>{err}</Txt> : null;
  const title = account?.base === robotBase(label.serial) ? "Sieć robota" : "Dodaj robota";
  const at = JOIN.findIndex((x) => x.id === phase);

  return (
    <Screen>
      {locked || step === "done" ? <Txt size={22} weight="700" style={{ minHeight: 44, lineHeight: 44 }}>{title}</Txt> : <BackTitle>{title}</BackTitle>}

      {step === "code" ? !manual ? (
        <Scanner onManual={() => setManual(true)} onLabel={(l) => { setLabel(l); void connect(l); }} />
      ) : (
        <>
          <Field label="Numer seryjny" value={label.serial} placeholder="fl-k7m3xq" placeholderTextColor={c.muted}
                 onChangeText={(v) => { setLabel((p) => ({ ...p, serial: v })); setErr(""); }} />
          <Field label="Kod parowania" value={label.code} textContentType="none" autoComplete="off" returnKeyType="go"
                 onChangeText={(v) => { setLabel((p) => ({ ...p, code: v })); setErr(""); }} onSubmitEditing={submit} />
          {error}
          <Btn label="Połącz" disabled={!label.serial || !label.code} onPress={submit} />
          <Btn kind="tint" label="Zeskanuj naklejkę" onPress={() => { setErr(""); setManual(false); }} />
        </>
      ) : null}

      {step === "connect" ? fail ? (
        <>
          <Card style={{ gap: 6 }}>
            <Txt size={17} weight="600" color={c.red}>{FAIL[fail].title}</Txt>
            <Txt size={15}>{FAIL[fail].text}</Txt>
          </Card>
          {fail === "denied" ? <Btn label="Otwórz Ustawienia" onPress={() => void Linking.openSettings()} /> : null}
          {bleAvailable ? <Btn kind={fail === "denied" ? "tint" : "primary"} label="Spróbuj ponownie" onPress={() => void connect(label)} /> : null}
          <Btn kind="tint" label="Zmień numer albo kod" onPress={() => { setManual(true); setStep("code"); }} />
        </>
      ) : <Waiting title={`Szukam robota ${label.serial}`} text="Zostań obok robota. To może potrwać do pół minuty." /> : null}

      {step === "have" ? (
        <>
          <Card style={{ gap: 6 }}>
            <Txt size={17} weight="600">Robot działa w sieci {info?.ssid}</Txt>
            <Txt size={15} color={c.muted}>Jest połączony z serwerem. Możesz zostawić tę sieć albo wybrać inną.</Txt>
          </Card>
          {error}
          <Btn label="Zostaw tę sieć" onPress={() => { if (robot.current) void finish(robot.current); else void connect(label); }} />
          <Btn kind="tint" label="Zmień sieć" onPress={() => { const r = robot.current; if (r) void run(() => toWifi(r)); else void connect(label); }} />
        </>
      ) : null}

      {step === "wifi" ? mode === "list" ? (
        <>
          {error}
          <Networks scan={scan} current={info?.wifi ? info.ssid : undefined} onPick={(v) => pick(v, "picked")} onManual={() => pick("", "manual")}
                    onRescan={() => { const r = robot.current; if (r) void run(() => search(r)); }} />
        </>
      ) : (
        <>
          {mode === "manual" ? <Field label="Nazwa sieci" value={ssid} onChangeText={(v) => { setSsid(v); setErr(""); }} />
            : <Group title="Wybrana sieć"><Row title={ssid} last /></Group>}
          <Field label="Hasło" autoFocus={mode === "picked"} value={pass} onChangeText={(v) => { setPass(v); setErr(""); }} secureTextEntry
                 textContentType="none" autoComplete="off" returnKeyType="go" onSubmitEditing={() => void join()} />
          <Txt size={14} color={c.muted}>Sieć 2,4 GHz z hasłem i dostępem do internetu.</Txt>
          {error}
          <Btn label="Połącz robota" disabled={!ssid || !pass} onPress={() => void join()} />
          <Btn kind="tint" label="Wybierz inną sieć" onPress={() => pick("", "list")} />
        </>
      ) : null}

      {step === "join" ? (
        <Card style={{ gap: 14 }}>
          {JOIN.map((x, i) => (
            <View key={x.id} style={{ flexDirection: "row", alignItems: "center", gap: 12, opacity: i > at ? 0.45 : 1 }}>
              <View style={{ width: 24, height: 24, alignItems: "center", justifyContent: "center" }}>
                {i < at ? <Icon name="ok" color={c.green} /> : i === at ? <ActivityIndicator color={c.green} /> : null}
              </View>
              <Txt style={{ flex: 1 }}>{x.label}</Txt>
            </View>
          ))}
          <Txt size={14} color={c.muted}>Zostań obok robota i nie zamykaj apki.</Txt>
        </Card>
      ) : null}

      {step === "login" ? <Waiting title="Łączę telefon z robotem" /> : null}

      {step === "service" ? (
        <>
          <Card style={{ gap: 6 }}>
            <Txt size={17} weight="600" color={c.green}>Robot jest w sieci {info?.ssid}</Txt>
            <Txt size={15}>Ta wersja oprogramowania robota nie przekazuje telefonowi hasła do serwera. Zaloguj się ręcznie.</Txt>
          </Card>
          <Btn label="Tryb serwisowy" onPress={() => router.replace({ pathname: "/serwis", params: { s: label.serial } })} />
        </>
      ) : null}

      {step === "done" ? (
        <>
          <Card style={{ gap: 6 }}>
            <Txt size={17} weight="600" color={c.green}>Gotowe</Txt>
            <Txt size={15}>Robot {label.serial} jest w sieci {info?.ssid} i połączony z telefonem.</Txt>
          </Card>
          <Btn label="Przejdź do robota" onPress={() => { router.dismissAll(); router.replace("/"); }} />
        </>
      ) : null}
    </Screen>
  );
}

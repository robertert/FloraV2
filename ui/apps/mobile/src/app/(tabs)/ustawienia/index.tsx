import { OTA_ACTIVE, netFailText, robotName, type AutoSwitch } from "@flora/core";
import { router } from "expo-router";
import { Alert } from "react-native";
import { isOnline, logOut, useSession, useSnapshot } from "../../../flora";
import { useTheme } from "../../../theme";
import { Btn, Group, Row, Screen, Title, Toggle, Txt, useCommand } from "../../../ui";

/** Pytanie przed komenda, ktorej nie da sie latwo cofnac. */
const ask = (title: string, text: string, yes: string) => new Promise<boolean>((resolve) =>
  Alert.alert(title, text, [
    { text: "Anuluj", style: "cancel", onPress: () => resolve(false) },
    { text: yes, style: "destructive", onPress: () => resolve(true) },
  ]));

export default function Ustawienia() {
  const c = useTheme();
  const s = useSnapshot(500);
  const { account } = useSession();
  const { run } = useCommand();
  const ota = useCommand(), boot = useCommand();
  const online = isOnline(s);
  const a = s.data["config_auto"];
  const on = (k: AutoSwitch) => (a ? !!a[k] : undefined);
  const o = s.data["tele/ota"];
  const net = s.data["net"];
  const updating = !!o?.state && OTA_ACTIVE.includes(o.state);
  const version = o?.current ?? (s.data["tele/boot"] as { version?: string } | undefined)?.version ?? "wersja nieznana";

  /* Misja jezdzi pilotem i liczy na straznika (hub_mission.h), wiec bez nich gasnie. */
  const set = (k: AutoSwitch) => async (v: boolean) => {
    if (!v && k === "guard_en" && !(await ask("Wyłączyć strażnika?",
      "Robot nie zatrzyma się sam przed przeszkodą." + (on("mission_en") ? " Szukanie słońca też zostanie wyłączone." : ""), "Wyłącz"))) return;
    if (!v && (k === "guard_en" || k === "pilot_en") && on("mission_en") && !(await run("mission", "stop")).ok) return;
    await run("config/" + k, v ? 1 : 0);
  };
  const sw = (k: AutoSwitch, label: string, blocked = false) =>
    <Toggle label={label} value={on(k)} disabled={!online || blocked} onChange={set(k)} />;
  const needs = !on("guard_en") || !on("pilot_en");

  return (
    <Screen>
      <Title>Ustawienia</Title>
      {!online ? <Txt size={15} color={c.muted}>Robot jest offline, zmiany będą możliwe po połączeniu.</Txt> : null}
      <Group title="Automatyka">
        <Row title="Strażnik" sub="Zatrzymuje przed przeszkodą">{sw("guard_en", "Strażnik")}</Row>
        <Row title="Jazda do punktu">{sw("pilot_en", "Jazda do punktu")}</Row>
        <Row title="Podlewanie">{sw("water_en", "Podlewanie")}</Row>
        <Row title="Szukanie słońca" sub="Wymaga strażnika i jazdy do punktu" last>
          {sw("mission_en", "Szukanie słońca", !on("mission_en") && needs)}</Row>
      </Group>
      <Group title="Robot">
        <Row title="Maszt z głowicą">
          <Toggle label="Maszt z głowicą" value={s.data["tele/mast"]?.on} disabled={!online}
                  onChange={(v) => run("mast", v ? "on" : "off")} /></Row>
        <Row title="Sieć WiFi" sub={!net ? (s.data["config"] as { wifi_ssid?: string } | undefined)?.wifi_ssid
          : net.src === "nvs" ? net.ssid : `${net.ssid} (zamiast ${net.want}: ${netFailText(net)})`}>
          <Btn small kind="tint" label="Zmień" disabled={!online} onPress={() => router.push("/ustawienia/wifi")} /></Row>
        <Row title="Oprogramowanie" sub={updating ? `Aktualizacja do ${o?.to || "najnowszej"}: ${o?.pct ?? 0}%`
          : o?.state === "failed" ? `${version}, ostatnia aktualizacja nieudana${o.err ? ": " + o.err : ""}` : version}>
          <Btn small kind="tint" label="Aktualizuj" busy={ota.busy || updating} disabled={!online}
               onPress={() => void ask("Zaktualizować robota?", "Robot zatrzyma się i uruchomi ponownie. Potrwa to kilka minut.", "Aktualizuj")
                 .then((y) => { if (y) void ota.run("ota", "latest"); })} /></Row>
        <Row title="Uruchom ponownie" last>
          <Btn small kind="danger" label="Restart" busy={boot.busy} disabled={!online}
               onPress={() => void ask("Uruchomić robota ponownie?", "Napęd i pompka staną, robot wróci za około minutę.", "Restart")
                 .then((y) => { if (y) void boot.run("reboot", "1"); })} /></Row>
      </Group>
      <Group title="Telefon">
        <Row title={account ? robotName(account.base) : ""} sub={account ? `${account.user || "bez loginu"}, ${account.url.replace(/^wss?:\/\//, "")}` : ""} last>
          <Btn small kind="danger" label="Odłącz" onPress={() => void ask("Odłączyć telefon?",
            "Apka zapomni hasło. Robot będzie działał dalej.", "Odłącz").then((y) => { if (y) void logOut(); })} /></Row>
      </Group>
    </Screen>
  );
}

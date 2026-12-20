import { SUN_GATE } from "@flora/core";
import { Card, Sparkline } from "../../components/ui";
import { useRobot } from "../../flora";

export function BodyTab() {
  const gate = useRobot((s) => (s.data["tele/nav_sun"] as { gate?: number } | undefined)?.gate);
  return (
    <div className="grid">
      <div className="subhead">Czujniki i wykonawcze bryly <span className="muted">tele/* - mierzy i publikuje sama bryla</span></div>
      <Card title="Zasilanie" topic="tele/power"><Sparkline topic="tele/power" fields={["a"]} /></Card>
      <Card title="Gleba" topic="tele/soil"><Sparkline topic="tele/soil" fields={["pct"]} /></Card>
      <Card title="Zbiornik i podlewanie" topic="tele/water">
        <p className="note" style={{ margin: "0 0 6px" }}>Dwa zrodla na jednym temacie: czujnik zbiornika (present, pin) i podlewanie (state, fault, ...).</p>
      </Card>
      <Card title="Pompka" topic="tele/pump" />
      <Card title="Maszt" topic="tele/mast" />
      <Card title="Temperatura (DS18B20)" topic="tele/temp">
        <p className="note" style={{ margin: "0 0 6px" }}>Mierzy pakiet baterii we wnetrzu bryly, nie powietrze (to BME280 w glowicy).</p>
      </Card>
      <Card title="Kompas sloneczny" topic="tele/nav_sun">
        <p className="note" style={{ margin: "0 0 6px" }}>
          {gate !== undefined ? "bramka: " + (SUN_GATE[gate] ?? gate) + ". " : ""}
          Liczy bryla z danych glowicy; warianty EKF plyna na tele/pose_*.</p>
      </Card>
      <Card title="System bryly" topic="tele/sys" />
    </div>
  );
}

export function HeadTab() {
  return (
    <div className="grid">
      <div className="subhead">Przez UART i bryle
        <span className="muted">head/* - glowica wysyla po UART, publikuje bryla. Cisza = maszt OFF albo zerwane lacze.</span></div>
      <Card title="Lacze UART" topic="head/link" />
      <Card title="Status glowicy" topic="head/status" />
      <Card title="Orientacja" topic="head/attitude"><Sparkline topic="head/attitude" fields={["hdg_deg"]} /></Card>
      <Card title="Magnetometr" topic="head/mag">
        <p className="note" style={{ margin: 0 }}>Wykres: pole poziome (skok = zaklocenie). Kalibracja w zakladce Kalibracje.</p>
        <Sparkline topic="head/mag" fields={["field_h_ut"]} />
      </Card>
      <Card title="Slonce (VEML7700)" topic="head/sun" />
      <Card title="Pogoda (BME280)" topic="head/weather" />
      <Card title="Przeszkody" topic="head/obstacles" />
      <Card title="AprilTagi" topic="head/tags" />
      <Card title="Kamera znacznikow" topic="head/cam" />
      <Card title="HELLO glowicy" topic="head/hello" />

      <div className="subhead">Wlasne WiFi glowicy
        <span className="muted">headstatus, head/boot, head/ota - niezalezne od UART. Komendy headcmd/* w zakladce Serwis.</span></div>
      <Card title="Start glowicy" topic="head/boot" />
      <Card title="OTA glowicy" topic="head/ota" />
    </div>
  );
}

/** Lista sieci, ktore widzi robot; ostatni wiersz to reczne wpisanie nazwy. */
import { signalText, type ScanResult } from "@flora/core";
import { ActivityIndicator, Pressable } from "react-native";
import { Icon } from "./icons";
import { useTheme } from "./theme";
import { Btn, Group, Row, Txt } from "./ui";

export function Networks({ scan, current, onPick, onManual, onRescan }: {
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

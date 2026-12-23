/** Wspolne klocki ekranow. */
import { command, failText, type CommandResult } from "@flora/core";
import { router } from "expo-router";
import { useRef, useState, type ReactNode } from "react";
import {
  ActivityIndicator, Alert, Pressable, ScrollView, Switch, Text, TextInput, View,
  type StyleProp, type TextInputProps, type TextStyle, type ViewStyle,
} from "react-native";
import { useSafeAreaInsets } from "react-native-safe-area-context";
import { flora } from "./flora";
import { Icon } from "./icons";
import { useTheme } from "./theme";

export const TAB_H = 64, BAR_H = 60;
export function useBottom() {
  const { bottom } = useSafeAreaInsets();
  const tabs = Math.max(bottom - 12, 12);
  return { tabs, bar: tabs + TAB_H + 10, content: tabs + TAB_H + BAR_H + 26 };
}

/** Polski przecinek dziesietny. */
export const comma = (s: string) => s.replace(/(\d)\.(\d)/g, "$1,$2");
export const cap = (s: string | null) => (s ? s.charAt(0).toUpperCase() + s.slice(1) : "");

/** Komenda z przycisku: blokada na czas czekania, odmowa jako komunikat. */
export function useCommand() {
  const [busy, setBusy] = useState(false);
  const lock = useRef(false);
  const run = async (cmd: string, payload: string | number = "", codes?: Record<string, string>): Promise<CommandResult> => {
    if (lock.current) return { ok: false, why: "offline" };
    lock.current = true; setBusy(true);
    const r = await command(flora.conn, cmd, payload);
    lock.current = false; setBusy(false);
    if (!r.ok) Alert.alert("Nie udało się", cap(failText(r, codes)) + ".");
    return r;
  };
  return { busy, run };
}

export function Txt({ children, size = 16, weight = "400", color, style, lines }: {
  children: ReactNode; size?: number; weight?: TextStyle["fontWeight"]; color?: string;
  style?: StyleProp<TextStyle>; lines?: number;
}) {
  const c = useTheme();
  return (
    <Text numberOfLines={lines} maxFontSizeMultiplier={1.3}
          style={[{ fontSize: size, fontWeight: weight, color: color ?? c.ink, fontVariant: ["tabular-nums"],
                    letterSpacing: size >= 26 ? -0.5 : 0 }, style]}>{children}</Text>
  );
}

export function Screen({ children, gap = 12 }: { children: ReactNode; gap?: number }) {
  const c = useTheme();
  const { top } = useSafeAreaInsets();
  const { content } = useBottom();
  return (
    <ScrollView style={{ flex: 1, backgroundColor: c.bg }}
                keyboardShouldPersistTaps="handled" automaticallyAdjustKeyboardInsets
                contentContainerStyle={{ paddingTop: top + 6, paddingHorizontal: 16, paddingBottom: content, gap }}>
      {children}
    </ScrollView>
  );
}

export function Title({ children, right }: { children: string; right?: ReactNode }) {
  return (
    <View style={{ flexDirection: "row", alignItems: "center", justifyContent: "space-between", minHeight: 44 }}>
      <Text accessibilityRole="header" maxFontSizeMultiplier={1.2}
            style={{ fontSize: 32, fontWeight: "700", letterSpacing: -0.5, color: useTheme().ink }}>{children}</Text>
      {right}
    </View>
  );
}

/** Naglowek podekranu z przyciskiem powrotu. */
export function BackTitle({ children }: { children: string }) {
  const c = useTheme();
  return (
    <View style={{ flexDirection: "row", alignItems: "center", gap: 10, minHeight: 44 }}>
      <Pressable accessibilityRole="button" accessibilityLabel="Wróć" onPress={() => router.back()}
                 style={{ width: 44, height: 44, borderRadius: 22, backgroundColor: c.card, alignItems: "center", justifyContent: "center" }}>
        <Icon name="back" color={c.ink} />
      </Pressable>
      <Txt size={22} weight="700">{children}</Txt>
    </View>
  );
}

export function Field({ label, ...p }: { label: string } & TextInputProps) {
  const c = useTheme();
  return (
    <View style={{ gap: 6 }}>
      <Txt size={14} weight="500" color={c.muted}>{label}</Txt>
      <TextInput accessibilityLabel={label} autoCapitalize="none" autoCorrect={false} spellCheck={false} {...p}
                 style={{ height: 52, paddingHorizontal: 16, borderWidth: 1.5, borderColor: c.field, borderRadius: 16,
                          backgroundColor: c.card, color: c.ink, fontSize: 17 }} />
    </View>
  );
}

export function Card({ children, style }: { children: ReactNode; style?: StyleProp<ViewStyle> }) {
  return <View style={[{ backgroundColor: useTheme().card, borderRadius: 22, padding: 16 }, style]}>{children}</View>;
}

type Kind = "primary" | "tint" | "danger" | "dangerFill" | "warnFill" | "blue";
export function Btn({ label, onPress, kind = "primary", small, busy, disabled, icon, style }: {
  label: string; onPress: () => void; kind?: Kind; small?: boolean; busy?: boolean; disabled?: boolean;
  icon?: ReactNode; style?: StyleProp<ViewStyle>;
}) {
  const c = useTheme();
  const [bg, fg] = {
    primary: [c.green, c.onFill], tint: [c.greenTint, c.green], danger: [c.redTint, c.red],
    dangerFill: [c.red, c.onFill], warnFill: [c.orange, c.onFill], blue: [c.blue, c.onFill],
  }[kind] as [string, string];
  const off = !!disabled || !!busy;
  return (
    <Pressable accessibilityRole="button" accessibilityLabel={label} accessibilityState={{ disabled: off, busy: !!busy }}
               disabled={off} onPress={onPress}
               style={({ pressed }) => [{
                 minHeight: small ? 44 : 54, borderRadius: small ? 16 : 18, paddingHorizontal: small ? 15 : 18,
                 backgroundColor: bg, alignItems: "center", justifyContent: "center",
                 opacity: disabled ? 0.45 : pressed ? 0.75 : 1,
               }, style]}>
      {/* Kolko zastepuje napis na jego miejscu - przycisk nie zmienia szerokosci. */}
      <View style={{ flexDirection: "row", alignItems: "center", gap: 9, opacity: busy ? 0 : 1 }}>
        {icon}
        <Txt size={small ? 15 : 17} weight="600" color={fg}>{label}</Txt>
      </View>
      {busy ? <ActivityIndicator color={fg} style={{ position: "absolute" }} /> : null}
    </Pressable>
  );
}

export function Group({ title, children }: { title: string; children: ReactNode }) {
  const c = useTheme();
  return (
    <View style={{ gap: 6 }}>
      <Txt size={14} weight="600" color={c.muted} style={{ marginLeft: 6 }}>{title}</Txt>
      <View style={{ backgroundColor: c.card, borderRadius: 20, overflow: "hidden" }}>{children}</View>
    </View>
  );
}

export function Row({ title, sub, children, last }: { title: string; sub?: string; children?: ReactNode; last?: boolean }) {
  const c = useTheme();
  return (
    <View style={{ minHeight: 54, paddingVertical: 5, paddingLeft: 16, paddingRight: 14, flexDirection: "row",
                   alignItems: "center", gap: 10, borderBottomWidth: last ? 0 : 1, borderColor: c.line }}>
      <View style={{ flex: 1 }}>
        <Txt weight="500">{title}</Txt>
        {sub ? <Txt size={13} color={c.muted}>{sub}</Txt> : null}
      </View>
      {children}
    </View>
  );
}

/** Przelacznik pokazuje stan z robota; na czas komendy - stan docelowy. */
export function Toggle({ label, value, onChange, disabled }: {
  label: string; value: boolean | undefined; onChange: (on: boolean) => Promise<unknown>; disabled?: boolean;
}) {
  const c = useTheme();
  const [want, setWant] = useState<boolean | null>(null);
  return (
    <Switch style={{ alignSelf: "center" }} accessibilityLabel={label} value={want ?? value ?? false}
            disabled={!!disabled || value === undefined || want !== null}
            trackColor={{ true: c.green, false: c.field }} ios_backgroundColor={c.field}
            onValueChange={(on) => { setWant(on); void onChange(on).finally(() => setWant(null)); }} />
  );
}

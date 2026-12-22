/** Tryb serwisowy: logowanie wprost do serwera, jak w panelu WWW. */
import { useState } from "react";
import { Image, KeyboardAvoidingView, ScrollView, TextInput, View, type TextInputProps } from "react-native";
import { useSafeAreaInsets } from "react-native-safe-area-context";
import { DEFAULT_ACCOUNT, logIn, normalizeUrl } from "../flora";
import { useTheme } from "../theme";
import { Btn, Txt } from "../ui";

function Field({ label, ...p }: { label: string } & TextInputProps) {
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

export default function Serwis() {
  const c = useTheme();
  const { top, bottom } = useSafeAreaInsets();
  const [a, setA] = useState(DEFAULT_ACCOUNT);
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState("");
  const set = (k: keyof typeof a) => (v: string) => { setA((p) => ({ ...p, [k]: v })); setErr(""); };
  const go = async () => {
    setBusy(true); setErr("");
    const e = await logIn({ url: normalizeUrl(a.url), base: a.base.trim().replace(/\/+$/, ""), user: a.user.trim(), pass: a.pass });
    if (e) { setErr(e); setBusy(false); }
  };
  return (
    <KeyboardAvoidingView behavior="padding" style={{ flex: 1, backgroundColor: c.bg }}>
      <ScrollView keyboardShouldPersistTaps="handled"
                  contentContainerStyle={{ paddingTop: top + 8, paddingBottom: bottom + 16, paddingHorizontal: 16, gap: 12 }}>
        <Image source={require("../../assets/robot.png")} style={{ height: 170, width: 150, alignSelf: "center" }} resizeMode="contain" />
        <Txt size={32} weight="700" style={{ textAlign: "center" }}>Tryb serwisowy</Txt>
        <Field label="Serwer" value={a.url} onChangeText={set("url")} keyboardType="url" />
        <Field label="Robot (prefiks tematów)" value={a.base} onChangeText={set("base")} />
        <Field label="Login" value={a.user} onChangeText={set("user")} textContentType="username" />
        <Field label="Hasło" value={a.pass} onChangeText={set("pass")} secureTextEntry textContentType="password"
               returnKeyType="go" onSubmitEditing={() => void go()} />
        {err ? <Txt size={15} weight="500" color={c.red}>{err}</Txt> : null}
        <Btn label={busy ? "Łączę" : "Połącz"} busy={busy} disabled={!a.url.trim() || !a.base.trim()} onPress={() => void go()}
             style={{ marginTop: 6 }} />
      </ScrollView>
    </KeyboardAvoidingView>
  );
}

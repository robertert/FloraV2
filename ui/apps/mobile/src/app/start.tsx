/** Pierwszy ekran bez konta: dodanie robota albo logowanie serwisowe. */
import { router } from "expo-router";
import { Image, View } from "react-native";
import { useSafeAreaInsets } from "react-native-safe-area-context";
import { useTheme } from "../theme";
import { Btn, Txt } from "../ui";

export default function Start() {
  const c = useTheme();
  const { top, bottom } = useSafeAreaInsets();
  return (
    <View style={{ flex: 1, backgroundColor: c.bg, paddingTop: top + 16, paddingBottom: bottom + 16, paddingHorizontal: 16 }}>
      <View style={{ flex: 1, alignItems: "center", justifyContent: "center", gap: 14 }}>
        <Image source={require("../../assets/robot.png")} style={{ height: 230, width: 200 }} resizeMode="contain" />
        <Txt size={32} weight="700">Dodaj swojego robota</Txt>
        <Txt color={c.muted} style={{ textAlign: "center" }}>
          Włącz robota i stań obok niego. Przygotuj hasło do swojego WiFi i kod z naklejki na robocie.
        </Txt>
      </View>
      <View style={{ gap: 10 }}>
        <Btn label="Dodaj robota" onPress={() => router.push("/dodaj")} />
        <Btn kind="tint" label="Tryb serwisowy" onPress={() => router.push("/serwis")} />
      </View>
    </View>
  );
}

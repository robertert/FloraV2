import { Stack } from "expo-router";
import { useTheme } from "../../../theme";

export default function RobotStack() {
  return (
    <Stack screenOptions={{ headerShown: false, contentStyle: { backgroundColor: useTheme().bg } }}>
      {/* Przesuwanie mapy w prawo nie moze cofac ekranu. */}
      <Stack.Screen name="mapa" options={{ gestureEnabled: false }} />
      <Stack.Screen name="tlo" options={{ gestureEnabled: false }} />
    </Stack>
  );
}

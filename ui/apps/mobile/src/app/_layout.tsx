import { Stack } from "expo-router";
import { StatusBar } from "expo-status-bar";
import { useEffect } from "react";
import { View } from "react-native";
import { restoreSession, useSession } from "../flora";
import { useTheme } from "../theme";

export default function Root() {
  const c = useTheme();
  const { ready, account } = useSession();
  useEffect(() => { void restoreSession(); }, []);
  if (!ready) return <View style={{ flex: 1, backgroundColor: c.bg }} />;
  return (
    <>
      <StatusBar style="auto" />
      <Stack screenOptions={{ headerShown: false, contentStyle: { backgroundColor: c.bg } }}>
        <Stack.Protected guard={!!account} redirectTo="start"><Stack.Screen name="(tabs)" /></Stack.Protected>
        <Stack.Protected guard={!account} redirectTo="(tabs)"><Stack.Screen name="start" /><Stack.Screen name="serwis" /></Stack.Protected>
        {/* Poza straznikami: konto pojawia sie w trakcie dodawania. */}
        <Stack.Screen name="dodaj" />
      </Stack>
    </>
  );
}

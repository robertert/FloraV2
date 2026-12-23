import { Stack } from "expo-router";
import { useTheme } from "../../../theme";

export default function UstawieniaStack() {
  return <Stack screenOptions={{ headerShown: false, contentStyle: { backgroundColor: useTheme().bg } }} />;
}

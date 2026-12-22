import { Stack } from "expo-router";
import { useTheme } from "../../../theme";

export default function RobotStack() {
  return <Stack screenOptions={{ headerShown: false, contentStyle: { backgroundColor: useTheme().bg } }} />;
}

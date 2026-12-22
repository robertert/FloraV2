import { useColorScheme } from "react-native";

const light = {
  bg: "#EDF1EE", card: "#FFFFFF", ink: "#14201A", muted: "#53625A", line: "#D3DCD6", field: "#82908A",
  seg: "#DCE3DE", green: "#17694A", greenTint: "#DCEDE4", orange: "#9C4208", orangeTint: "#FBE9DC",
  red: "#C4261D", redTint: "#FBE3E1", blue: "#1C5FA8", blueTint: "#E3EEF9", onFill: "#FFFFFF",
  bar: "#14201A", barText: "#FFFFFF", barMuted: "#C3CEC8", barOff: "#3A4740", far: "#8DB8A3", mid: "#C8691F",
  map: "#E1E9E4", mapLine: "#CBD6CF", mapArea: "#F4F8F5",
};
export type Theme = typeof light;
const dark: Theme = {
  bg: "#0E1511", card: "#1A231E", ink: "#EDF3EF", muted: "#A3B1A9", line: "#2D3932", field: "#6F7F76",
  seg: "#243029", green: "#7FD0AC", greenTint: "#1D3A2D", orange: "#F0A46A", orangeTint: "#3B2415",
  red: "#FF8A80", redTint: "#43201D", blue: "#8DBDF0", blueTint: "#1B2E43", onFill: "#0E1511",
  bar: "#26332C", barText: "#FFFFFF", barMuted: "#C3CEC8", barOff: "#46544C", far: "#4F7C67", mid: "#D98544",
  map: "#121B16", mapLine: "#233029", mapArea: "#19241E",
};
/** STOP ma jeden kolor w obu motywach. */
export const STOP_RED = "#C4261D";

export const useTheme = (): Theme => (useColorScheme() === "dark" ? dark : light);

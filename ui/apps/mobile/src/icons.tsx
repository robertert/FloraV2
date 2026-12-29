import Svg, { Path } from "react-native-svg";

const D = {
  robot: "M5 11h14a2 2 0 0 1 2 2v3a2 2 0 0 1-2 2h-8M7 18H5a2 2 0 0 1-2-2v-3a2 2 0 0 1 2-2M11.2 19a2.2 2.2 0 1 1-4.4 0 2.2 2.2 0 0 1 4.4 0M17 11V5.6M18.6 4a1.6 1.6 0 1 1-3.2 0 1.6 1.6 0 0 1 3.2 0",
  pad: "M12 3v18M3 12h18M9 6l3-3 3 3M9 18l3 3 3-3M6 9l-3 3 3 3M18 9l3 3-3 3",
  settings: "M4 7h9M17 7h3M4 17h3M11 17h9M17 7a2 2 0 1 1-4 0 2 2 0 0 1 4 0M11 17a2 2 0 1 1-4 0 2 2 0 0 1 4 0",
  map: "M3 6l6-2 6 2 6-2v14l-6 2-6-2-6 2zM9 4v14M15 6v14",
  layers: "m12 3 9 5-9 5-9-5zM3 12.5l9 5 9-5M3 17l9 5 9-5",
  stake: "M6 3h12v9H6zM12 12v9M9.5 7.5h5",
  fit: "M4 9V4h5M20 9V4h-5M4 15v5h5M20 15v5h-5",
  locate: "M12 2v4M12 18v4M2 12h4M18 12h4M18 12a6 6 0 1 1-12 0 6 6 0 0 1 12 0",
  drop: "M12 3c4 5 6 8 6 11a6 6 0 0 1-12 0c0-3 2-6 6-11z",
  right: "m9 5 7 7-7 7", back: "m15 5-7 7 7 7", close: "M6 6l12 12M18 6 6 18",
  ok: "m5 12 5 5 9-10", warn: "M12 4 2.8 20h18.4L12 4zM12 10v4M12 17v.2",
  block: "M21 12a9 9 0 1 1-18 0 9 9 0 0 1 18 0M5.7 5.7l12.6 12.6",
  arrows: "m9 6 3-3 3 3M9 18l3 3 3-3M6 9l-3 3 3 3M18 9l3 3-3 3",
  stick: "M21 12a9 9 0 1 1-18 0 9 9 0 0 1 18 0M15.5 12a3.5 3.5 0 1 1-7 0 3.5 3.5 0 0 1 7 0",
  fwd: "m5 15 7-7 7 7", rev: "m5 9 7 7 7-7", left: "m15 5-7 7 7 7", turnRight: "m9 5 7 7-7 7",
} as const;
export type IconName = keyof typeof D;

export function Icon({ name, size = 24, color, width = 2 }: { name: IconName; size?: number; color: string; width?: number }) {
  return (
    <Svg width={size} height={size} viewBox="0 0 24 24" fill="none" accessibilityElementsHidden>
      <Path d={D[name]} stroke={color} strokeWidth={width} strokeLinecap="round" strokeLinejoin="round" />
    </Svg>
  );
}

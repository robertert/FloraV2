import { TabList, TabSlot, TabTrigger, Tabs, type TabTriggerSlotProps } from "expo-router/ui";
import type { ComponentProps } from "react";
import { Pressable } from "react-native";
import { StopBar } from "../../StopBar";
import { Icon, type IconName } from "../../icons";
import { useTheme } from "../../theme";
import { TAB_H, Txt, useBottom } from "../../ui";

function Tab({ isFocused, label, icon, ref, ...p }: TabTriggerSlotProps & { label: string; icon: IconName }) {
  const c = useTheme();
  const color = isFocused ? c.green : c.muted;
  return (
    <Pressable ref={ref as ComponentProps<typeof Pressable>["ref"]} {...p} accessibilityRole="tab" accessibilityLabel={label} accessibilityState={{ selected: !!isFocused }}
               style={{ flex: 1, alignItems: "center", justifyContent: "center", gap: 2, borderRadius: 26,
                        backgroundColor: isFocused ? c.greenTint : "transparent" }}>
      <Icon name={icon} color={color} />
      <Txt size={12} weight="600" color={color}>{label}</Txt>
    </Pressable>
  );
}

export default function TabsLayout() {
  const c = useTheme();
  const { tabs } = useBottom();
  return (
    <Tabs style={{ flex: 1, backgroundColor: c.bg }}>
      <TabSlot />
      {/* TabList musi byc bezposrednim dzieckiem Tabs - z niego router bierze liste zakladek. */}
      <TabList style={{ position: "absolute", left: 16, right: 16, bottom: tabs, height: TAB_H, borderRadius: 32, padding: 6,
                        backgroundColor: c.card, shadowColor: "#000", shadowOpacity: 0.12, shadowRadius: 16,
                        shadowOffset: { width: 0, height: 6 } }}>
        <TabTrigger name="robot" href="/" asChild><Tab label="Robot" icon="robot" /></TabTrigger>
        <TabTrigger name="jazda" href="/jazda" asChild><Tab label="Jazda" icon="pad" /></TabTrigger>
        <TabTrigger name="ustawienia" href="/ustawienia" asChild><Tab label="Ustawienia" icon="settings" /></TabTrigger>
      </TabList>
      <StopBar />
    </Tabs>
  );
}

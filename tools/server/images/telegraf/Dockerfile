# Telegraf z mapowaniem tematow MQTT na pomiary. Kontekst: korzen repo.
# Nie schodzic ponizej 1.41: 1.32 i 1.36 po nieudanym laczeniu z brokerem przyjmuja
# 1000 wiadomosci i staja (T-04, 27.12.2026).
FROM telegraf:1.41.0
COPY tools/telemetry/telegraf.conf /etc/telegraf/telegraf.conf

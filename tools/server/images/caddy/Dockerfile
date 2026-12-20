# Caddy z konfiguracja i panelami. Kontekst budowania: korzen repo.
#
# Dwa panele na czas migracji (docs/PLAN_PANELU.md):
#   /panel/   stary, jeden plik tools/dashboard/index.html
#   /panel2/  nowy, React z ui/ - budowany tutaj, testy rdzenia musza przejsc

FROM node:24-alpine AS panel
WORKDIR /ui
# Najpierw same manifesty: warstwa z node_modules zostaje w cache, dopoki
# nie zmienia sie zaleznosci.
COPY ui/package.json ui/package-lock.json ./
COPY ui/packages/core/package.json packages/core/
COPY ui/apps/panel/package.json apps/panel/
RUN npm ci
COPY ui/ ./
RUN npm test && npm run build

FROM caddy:2.8.4
COPY tools/server/Caddyfile /etc/caddy/Caddyfile
COPY tools/dashboard/ /srv/panel/
COPY --from=panel /ui/apps/panel/dist/ /srv/panel2/
# Wersja serwera widoczna w naglowku panelu. CI podaje tag (vX.Y.Z),
# budowa lokalna zostawia "dev".
ARG FLORA_VERSION=dev
RUN echo "$FLORA_VERSION" > /srv/panel/version.txt && cp /srv/panel/version.txt /srv/panel2/version.txt

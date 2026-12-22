/* Apka stoi poza npm workspaces: Expo wymaga dokladnie jednej wersji Reacta,
 * a panel ma swoja. Wspolny jest tylko kod packages/core, brany jako zrodlo TS;
 * jego zaleznosci (mqtt, zustand) apka ma u siebie. */
const { getDefaultConfig } = require("expo/metro-config");
const path = require("path");

const core = path.resolve(__dirname, "../../packages/core");
const own = (name) => path.resolve(__dirname, "node_modules", name);

const config = getDefaultConfig(__dirname);
config.watchFolders = [...(config.watchFolders ?? []), core];
config.resolver.extraNodeModules = { "@flora/core": core, mqtt: own("mqtt"), zustand: own("zustand") };
module.exports = config;

import { AppRegistry } from "react-native";
import { LoadSkiaWeb } from "react-native-skia/src/web";

import App from "./src/App";
import { name as appName } from "./app.json";

AppRegistry.registerComponent(appName, () => App);

const rootTag = document.getElementById("root");

if (process.env.NODE_ENV !== "production") {
  if (!rootTag) {
    throw new Error(
      'Required HTML element with id "root" was not found in the document HTML.'
    );
  }
}

// Skia draws with this device; the example also makes textures on it (see
// src/web/textureImages.ts). skia-wasm.wasm is served by Metro (see
// metro.config.js).
const start = async () => {
  const adapter = await navigator.gpu?.requestAdapter();
  const device = await adapter?.requestDevice();
  globalThis.skiaDevice = device;
  await LoadSkiaWeb({ device, locateFile: (file) => `/${file}` });
  AppRegistry.runApplication(appName, { rootTag });
};
start();

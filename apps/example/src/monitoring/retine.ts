import { init } from "@retine/react-native";
import { observeSkia } from "@retine/react-native/skia";
import { Platform } from "react-native";
import { Skia } from "react-native-skia";

import config from "../../retine.json";

import { navigationRef } from "./navigation";

// Release builds report to the project of retine.json, whose key is public: it
// can only add reports. CI, the benchmarks and the web do not report. The
// variables are inlined by Babel when the app is bundled, see
// monitoring/README.md.
const enabled =
  !__DEV__ &&
  process.env.CI !== "true" &&
  Platform.OS !== "web" &&
  !process.env.SKIA_BENCH;

export const retine = enabled
  ? init({
      ...config,
      endpoint: process.env.RETINE_ENDPOINT || config.endpoint,
      app: { name: "example", version: process.env.RETINE_APP_VERSION },
      performance: true,
      screen: () =>
        navigationRef.isReady()
          ? navigationRef.getCurrentRoute()?.name
          : undefined,
    })
  : null;

/** What the GPU of Skia reported since the last call, see getGPUErrors(). */
let lastGPUError = 0;
export const reportGPUErrors = () => {
  for (const { id, type, message } of Skia.getGPUErrors()) {
    if (id > lastGPUError) {
      lastGPUError = id;
      retine?.captureError(message, {
        type: type === "unknown" ? "internal" : type,
        source: "Skia",
      });
    }
  }
};

export const startMonitoring = () => {
  if (!retine) {
    return;
  }
  observeSkia(retine, Skia);
  setInterval(reportGPUErrors, 1000);
  const previous = ErrorUtils.getGlobalHandler();
  ErrorUtils.setGlobalHandler((error, isFatal) => {
    retine.captureError(error);
    retine.flush();
    previous(error, isFatal);
  });
};

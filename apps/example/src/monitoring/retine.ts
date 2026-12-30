import { init } from "@retine/react-native";
import { observeSkia } from "@retine/react-native/skia";
import { Skia } from "react-native-skia";

import { navigationRef } from "./navigation";

// Inlined by Babel when the app is bundled, see monitoring/README.md. A build
// made without them reports nothing.
const projectId = process.env.RETINE_PROJECT_ID;
const key = process.env.RETINE_KEY;

export const retine =
  projectId && key
    ? init({
        projectId,
        key,
        endpoint: process.env.RETINE_ENDPOINT,
        app: { name: "example", version: process.env.RETINE_APP_VERSION },
        development: __DEV__,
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

import fs from "fs";

import { create, globals } from "webgpu";
import { LoadSkiaWeb } from "react-native-skia/src/web/LoadSkiaWeb";

// Dawn lives as long as what create() returns.
let gpu: ReturnType<typeof create> | undefined;

// Skia on skia-wasm, drawing with a GPUDevice of Dawn's bindings for Node.
export const loadSkia = async () => {
  Object.assign(globalThis, globals);
  gpu = gpu ?? create([]);
  const adapter = await gpu.requestAdapter();
  if (!adapter) {
    throw new Error("Dawn found no GPU.");
  }
  const device = await adapter.requestDevice();
  await LoadSkiaWeb({
    device,
    wasmBinary: fs.readFileSync(require.resolve("skia-wasm/skia-wasm.wasm")),
  });
};

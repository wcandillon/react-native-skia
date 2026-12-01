/// <reference types="@webgpu/types" />
/**
 * Skia on Dawn's bindings for Node (the webgpu package): the module the web
 * runs, on a GPUDevice that comes from Dawn instead of a page.
 */
import fs from "fs";

import { create, globals } from "webgpu";

import { LoadSkiaWeb } from "../web/LoadSkiaWeb";

// Dawn lives as long as what create() returns. If that is collected while a
// device is in use, the process crashes.
let gpu: GPU | undefined;

export const loadSkiaOnNode = async () => {
  if (global.SkiaWasm !== undefined) {
    return;
  }
  // GPUBufferUsage and the classes, which the glue of Emscripten looks for.
  Object.assign(globalThis, globals);
  gpu = create([]);
  const adapter = await gpu.requestAdapter();
  if (!adapter) {
    throw new Error("Dawn found no GPU.");
  }
  const device = await adapter.requestDevice();
  const wasmBinary = fs.readFileSync(
    require.resolve("skia-wasm/skia-wasm.wasm")
  );
  await LoadSkiaWeb({ device, wasmBinary });
};

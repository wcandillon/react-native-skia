/// <reference types="@webgpu/types" />
/**
 * skia-wasm on Dawn's bindings for Node (the webgpu package), for the tests
 * that run with SKIA_BACKEND=wasm: the module the web will draw with, on a
 * GPUDevice that comes from Dawn instead of a page.
 */
import fs from "fs";

import type { Skia as SkiaWasm } from "skia-wasm";

declare global {
  var SkiaWasm: SkiaWasm;
}

// Dawn lives as long as what create() returns. If that is collected while a
// device is in use, the process crashes.
let gpu: GPU | undefined;

export const loadSkiaOnNode = async () => {
  if (global.SkiaWasm !== undefined) {
    return;
  }
  const { create, globals } = await import("webgpu");
  // GPUBufferUsage and the classes, which the glue of Emscripten looks for.
  Object.assign(globalThis, globals);
  gpu = gpu ?? create([]);
  const adapter = await gpu.requestAdapter();
  if (!adapter) {
    throw new Error("Dawn found no GPU.");
  }
  const device = await adapter.requestDevice();
  const { Skia } = await import("skia-wasm");
  const { default: factory } = await import("skia-wasm/skia-wasm.js");
  const wasmBinary = fs.readFileSync(
    require.resolve("skia-wasm/skia-wasm.wasm")
  );
  global.SkiaWasm = await Skia.init({
    device,
    module: () => factory({ wasmBinary }),
  });
};

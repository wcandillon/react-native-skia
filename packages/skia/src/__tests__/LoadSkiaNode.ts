/**
 * skia-wasm on Dawn's bindings for Node (the webgpu package), for the tests
 * that run with SKIA_BACKEND=wasm, or on the CPU with SKIA_BACKEND=cpu: the
 * module the web will draw with, loaded as headless rendering does.
 */
import type { Skia as SkiaWasm } from "skia-wasm";

import { loadSkiaWasm, loadSkiaWasmOnCPU } from "../headless/LoadSkiaNode";

declare global {
  var SkiaWasm: SkiaWasm;
}

export const loadSkiaOnNode = async () => {
  if (global.SkiaWasm === undefined) {
    global.SkiaWasm = await (process.env.SKIA_BACKEND === "cpu"
      ? loadSkiaWasmOnCPU()
      : loadSkiaWasm());
  }
};

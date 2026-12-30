/**
 * skia-wasm on Dawn's bindings for Node (the webgpu package), for the tests
 * that run with SKIA_BACKEND=wasm: the module the web will draw with, loaded
 * as headless rendering does.
 */
import type { Skia as SkiaWasm } from "skia-wasm";

import { loadSkiaWasm } from "../headless/LoadSkiaNode";

declare global {
  var SkiaWasm: SkiaWasm;
}

export const loadSkiaOnNode = async () => {
  if (global.SkiaWasm === undefined) {
    global.SkiaWasm = await loadSkiaWasm();
  }
};

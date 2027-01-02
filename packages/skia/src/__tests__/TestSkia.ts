/**
 * The Skia API the tests run on: CanvasKit by default, skia-wasm on Dawn with
 * SKIA_BACKEND=wasm, and on the CPU with SKIA_BACKEND=cpu. Each backend is required only when it is selected, so
 * the CanvasKit run does not need Dawn.
 */
import type { Skia } from "../skia/types";

/** skia-wasm on the CPU. */
export const CPU = process.env.SKIA_BACKEND === "cpu";
/** skia-wasm, on either. */
export const WASM = CPU || process.env.SKIA_BACKEND === "wasm";

export const loadTestSkia = async (): Promise<Skia> => {
  if (WASM) {
    try {
      const { loadSkiaOnNode } = require("./LoadSkiaNode");
      await loadSkiaOnNode();
      const { JsiSkApi } = require("../skia/wasm");
      return JsiSkApi(global.SkiaWasm, { codecs: true });
    } catch (e) {
      // jest prints the type errors ts-jest throws from a hook as an empty
      // message: an error of our own keeps them readable.
      throw new Error(
        `Could not load skia-wasm: ${e instanceof Error ? e.message : e}`
      );
    }
  }
  const { LoadSkiaWeb } = require("../web/LoadSkiaWeb");
  await LoadSkiaWeb();
  const { JsiSkApi } = require("../skia/web");
  return JsiSkApi(global.CanvasKit);
};

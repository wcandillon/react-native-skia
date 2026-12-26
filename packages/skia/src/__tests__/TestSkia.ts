/**
 * The Skia API the tests run on: CanvasKit by default, skia-wasm on Dawn with
 * SKIA_BACKEND=wasm. Each backend is required only when it is selected, so
 * the CanvasKit run does not need Dawn.
 */
import type { Skia } from "../skia/types";

export const WASM = process.env.SKIA_BACKEND === "wasm";

export const loadTestSkia = async (): Promise<Skia> => {
  if (WASM) {
    const { loadSkiaOnNode } = require("./LoadSkiaNode");
    await loadSkiaOnNode();
    require("./TestImages").installTestEncoder();
    const { JsiSkApi } = require("../skia/wasm");
    return JsiSkApi(global.SkiaWasm);
  }
  const { LoadSkiaWeb } = require("../web/LoadSkiaWeb");
  await LoadSkiaWeb();
  const { JsiSkApi } = require("../skia/web");
  return JsiSkApi(global.CanvasKit);
};

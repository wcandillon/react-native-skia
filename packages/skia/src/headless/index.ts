import type { ReactNode } from "react";

import type { Skia as SkiaApi, SkSurface } from "../skia/types";
import { JsiSkApi } from "../skia/web";
import { SkiaSGRoot } from "../sksg/Reconciler";

export * from "../renderer/components";
export * from "../skia/types";

let Skia: SkiaApi | undefined;
let loading: Promise<SkiaApi> | undefined;

const loadApi = async () => {
  // Imported here: skia-wasm is not installed where only CanvasKit is used.
  const { loadSkiaWasm } = await import("./LoadSkiaNode");
  const sk = await loadSkiaWasm();
  const { JsiSkApi: makeApi } = await import("../skia/wasm");
  return makeApi(sk, { codecs: true });
};

/**
 * Loads Skia for Node: Skia Graphite (the skia-wasm package) on the GPU,
 * through Dawn (the webgpu package). Await it before anything else of this
 * module. Calling it again is a no-op.
 *
 * Without it, this module draws with CanvasKit, on the CPU, once LoadSkiaWeb()
 * has loaded it.
 */
export const LoadSkiaHeadless = async () => {
  if (loading === undefined) {
    if (Skia !== undefined) {
      throw new Error(
        "[react-native-skia] LoadSkiaHeadless() was called after drawing with CanvasKit: call it first, and not LoadSkiaWeb()."
      );
    }
    loading = loadApi();
  }
  try {
    Skia = await loading;
  } catch (e) {
    // Let a later call retry.
    loading = undefined;
    throw e;
  }
};

const getSkia = () => {
  if (Skia === undefined) {
    if (global.CanvasKit === undefined) {
      throw new Error(
        "[react-native-skia] Skia is not loaded: await LoadSkiaHeadless() first."
      );
    }
    Skia = JsiSkApi(global.CanvasKit);
  }
  return Skia;
};

export const makeOffscreenSurface = (width: number, height: number) =>
  getSkia().Surface.MakeOffscreen(width, height);

export const getSkiaExports = () => ({ Skia: getSkia() });

export const drawOffscreen = async (surface: SkSurface, element: ReactNode) => {
  const root = new SkiaSGRoot(getSkia());
  await root.render(element);
  const canvas = surface.getCanvas();
  root.drawOnCanvas(canvas);
  root.unmount();
  surface.flush();
  return surface.makeImageSnapshot();
};

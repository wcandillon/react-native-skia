import type { ReactNode } from "react";

import type { SkSurface } from "../skia";
import { JsiSkApi } from "../skia/web";
import { SkiaSGRoot } from "../sksg/Reconciler";

export * from "../renderer/components";
export * from "../skia/types";
export { LoadSkiaWeb } from "../web/LoadSkiaWeb";

let Skia: ReturnType<typeof JsiSkApi> | undefined;

/**
 * Skia on skia-wasm. Headless, it draws with the GPUDevice given to
 * LoadSkiaWeb({ device }): in Node, one of Dawn's bindings (the `webgpu`
 * package).
 */
const getSkia = () => {
  if (global.SkiaWasm === undefined) {
    throw new Error(
      "[react-native-skia] Call `await LoadSkiaWeb({ device })` first, with a GPUDevice (in Node, from the `webgpu` package)."
    );
  }
  if (!Skia) {
    Skia = JsiSkApi(global.SkiaWasm);
  }
  return Skia;
};

export const makeOffscreenSurface = (width: number, height: number) => {
  return getSkia().Surface.MakeOffscreen(width, height);
};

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

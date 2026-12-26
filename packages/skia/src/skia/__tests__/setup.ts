import type { Skia as SkiaApi } from "../types";
import { WASM, loadTestSkia } from "../../__tests__/TestSkia";

let Skia: SkiaApi;

beforeAll(async () => {
  Skia = await loadTestSkia();
});

export const setupSkia = (width = 256, height = 256) => {
  expect(Skia).toBeDefined();
  // skia-wasm draws with Graphite: its surfaces are on the GPU.
  const surface = WASM
    ? Skia.Surface.MakeOffscreen(width, height)!
    : Skia.Surface.MakeRaster(width, height)!;
  expect(surface).toBeDefined();
  const canvas = surface.getCanvas();
  expect(canvas).toBeDefined();
  return {
    surface,
    width,
    height,
    center: { x: width / 2, y: height / 2 },
    canvas,
    Skia,
  };
};

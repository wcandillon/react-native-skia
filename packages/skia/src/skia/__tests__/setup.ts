import { loadSkiaOnNode } from "../../__tests__/LoadSkiaNode";
import { installTestEncoder } from "../../__tests__/TestImages";
import { JsiSkApi } from "../web";

let Skia: ReturnType<typeof JsiSkApi>;

beforeAll(async () => {
  await loadSkiaOnNode();
  installTestEncoder();
  Skia = JsiSkApi(global.SkiaWasm);
});

export const setupSkia = (width = 256, height = 256) => {
  expect(Skia).toBeDefined();
  const surface = Skia.Surface.MakeOffscreen(width, height)!;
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

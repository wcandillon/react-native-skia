import { setFlagsFromString } from "v8";
import { runInNewContext } from "vm";

import { CPU } from "../../../__tests__/TestSkia";
import { setupSkia } from "../../__tests__/setup";
import type { DecodedAnimation } from "../Decode";
import type { WebContext } from "../Host";
import { JsiSkAnimatedImage } from "../JsiSkAnimatedImage";
import { createImageTexture } from "../Textures";

const collectGarbage = async () => {
  setFlagsFromString("--expose-gc");
  const gc = runInNewContext("gc") as () => void;
  for (let i = 0; i < 5; i++) {
    // A WeakRef keeps its target until the end of the job.
    await new Promise((resolve) => setTimeout(resolve, 0));
    gc();
  }
};

// jest cannot print a Skia object, which holds the wasm heap.
const isCollected = (ref: WeakRef<object>) => ref.deref() === undefined;

describe("Lifetimes", () => {
  it("collects what nothing refers to", async () => {
    const { Skia } = setupSkia();
    const surface = new WeakRef(
      (() => Skia.Surface.MakeOffscreen(8, 8)! as object)()
    );
    await collectGarbage();
    expect(isCollected(surface)).toBe(true);
  });

  it("keeps the surface of a canvas in use", async () => {
    const { Skia } = setupSkia();
    const { canvas, surface } = (() => {
      const owner = Skia.Surface.MakeOffscreen(8, 8)!;
      return { canvas: owner.getCanvas(), surface: new WeakRef(owner) };
    })();
    await collectGarbage();
    expect(isCollected(surface)).toBe(false);
    canvas.clear(Skia.Color("cyan"));
    const pixels = await canvas.readPixels(0, 0, {
      width: 1,
      height: 1,
      colorType: 4,
      alphaType: 3,
    });
    expect(Array.from(pixels!)).toEqual([0, 255, 255, 255]);
  });

  it("keeps the recorder of a canvas in use", async () => {
    const { Skia } = setupSkia();
    const { canvas, recorder } = (() => {
      const owner = Skia.PictureRecorder();
      return { canvas: owner.beginRecording(), recorder: new WeakRef(owner) };
    })();
    await collectGarbage();
    expect(isCollected(recorder)).toBe(false);
    expect(() => canvas.clear(Skia.Color("cyan"))).not.toThrow();
  });

  it("disposes an image and its raster image separately", async () => {
    const { Skia, surface, canvas } = setupSkia(8, 8);
    canvas.clear(Skia.Color("cyan"));
    const image = surface.makeImageSnapshot();
    const raster = await image.makeRasterImage();
    const other = await raster.makeRasterImage();
    expect(raster === image).toBe(false);
    image.dispose();
    image.dispose();
    expect(() => image.width()).toThrow("was disposed");
    expect(raster.width()).toBe(8);
    raster.dispose();
    expect(Array.from((await other.readPixels())!.slice(0, 4))).toEqual([
      0, 255, 255, 255,
    ]);
    await expect(image.makeRasterImage()).rejects.toThrow("was disposed");
  });

  it("keeps a raster image when its source takes a new snapshot", async () => {
    const { Skia, surface, canvas } = setupSkia(8, 8);
    canvas.clear(Skia.Color("cyan"));
    const image = surface.makeImageSnapshot();
    const raster = await image.makeRasterImage();
    canvas.clear(Skia.Color("red"));
    surface.makeImageSnapshot(undefined, image);
    const first = async (source: typeof image) =>
      Array.from((await source.readPixels())!.slice(0, 4));
    expect(await first(image)).toEqual([255, 0, 0, 255]);
    expect(await first(raster)).toEqual([0, 255, 255, 255]);
  });

  // The frames are textures.
  (CPU ? it.skip : it)(
    "frees the frames an animated image never showed",
    () => {
      const { canvas } = setupSkia(8, 8);
      const ctx = Reflect.get(canvas, "ctx") as WebContext;
      const animation: DecodedAnimation = {
        frames: [0, 1, 2].map(() => ({
          texture: createImageTexture(ctx, 4, 4),
          duration: 10,
        })),
        repetitionCount: 0,
      };
      const destroyed = animation.frames.map(({ texture }) =>
        jest.spyOn(texture, "destroy")
      );
      const animated = new JsiSkAnimatedImage(ctx, animation);
      const frame = animated.getCurrentFrame();
      animated.dispose();
      animated.dispose();
      // The first one may still be drawn.
      expect(destroyed.map((spy) => spy.mock.calls.length)).toEqual([0, 1, 1]);
      expect(frame.width()).toBe(4);
      expect(() => animated.getCurrentFrame()).toThrow("was disposed");
    }
  );
});

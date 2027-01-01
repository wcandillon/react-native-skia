import { setupSkia } from "../../__tests__/setup";
import {
  AlphaType,
  ColorType,
  FilterMode,
  MipmapMode,
  SaveLayerFlag,
} from "../../types";
import type { Skia as SkiaApi, SkImage, SkSurface } from "../../types";
import type { WebContext } from "../Host";
import { textureFrom } from "../Decode";
import { JsiSkImage } from "../JsiSkImage";

const pixelAt = async (surface: SkSurface, x: number, y: number) =>
  Array.from(
    (await surface.makeImageSnapshot().readPixels(x, y, {
      width: 1,
      height: 1,
      colorType: 4,
      alphaType: 3,
    }))!
  );

// One white column in 16: only the mip levels average them.
const makeStripes = (Skia: SkiaApi, size = 256) => {
  const pixels = new Uint8Array(size * size * 4);
  for (let i = 0; i < size * size; i++) {
    pixels.fill((i % size) % 16 === 8 ? 255 : 0, i * 4, i * 4 + 3);
    pixels[i * 4 + 3] = 255;
  }
  return Skia.Image.MakeRaster(
    {
      width: size,
      height: size,
      colorType: ColorType.RGBA_8888,
      alphaType: AlphaType.Opaque,
    },
    Skia.Data.fromBytes(pixels),
    size * 4
  )!;
};

describe("Images", () => {
  it("samples the mipmaps of makeTextureImage()", async () => {
    const { Skia } = setupSkia();
    const stripes = makeStripes(Skia);
    const mipmapped = stripes.makeTextureImage({ mipmapped: true });
    expect(mipmapped === stripes).toBe(false);
    expect(mipmapped.width()).toBe(256);
    expect(mipmapped.getImageInfo().alphaType).toBe(AlphaType.Opaque);
    const again = mipmapped.makeTextureImage({ mipmapped: true });
    expect(again === mipmapped).toBe(true);
    expect(stripes.makeTextureImage() === stripes).toBe(true);
    const reds = async (image: SkImage) => {
      const surface = Skia.Surface.MakeOffscreen(16, 16)!;
      // Not drawImageRectOptions(): Skia drops the mipmaps there, on native
      // too, as they would sample outside of the source rectangle.
      const canvas = surface.getCanvas();
      canvas.scale(1 / 16, 1 / 16);
      canvas.drawImageOptions(
        image,
        0,
        0,
        FilterMode.Linear,
        MipmapMode.Linear
      );
      const pixels = (await surface.makeImageSnapshot().readPixels())!;
      return Array.from({ length: 256 }, (_, i) => pixels[i * 4]);
    };
    // The average: 255 / 16.
    (await reds(mipmapped)).forEach((red) => {
      expect(red).toBeGreaterThanOrEqual(14);
      expect(red).toBeLessThanOrEqual(18);
    });
    // The source is not touched, and its copy outlives it.
    expect(stripes.width()).toBe(256);
    stripes.dispose();
    expect((await reds(mipmapped))[0]).toBeGreaterThanOrEqual(14);
  });

  it("rejects an image over the size limit of a texture", () => {
    const { Skia, canvas } = setupSkia();
    const ctx = Reflect.get(canvas, "ctx") as WebContext;
    const width = ctx.device.limits.maxTextureDimension2D + 1;
    const tooLarge = expect.objectContaining({ name: "SkiaValidationError" });
    expect(() =>
      Skia.Image.MakeRaster(
        {
          width,
          height: 1,
          colorType: ColorType.RGBA_8888,
          alphaType: AlphaType.Premul,
        },
        Skia.Data.fromBytes(new Uint8Array(width * 4)),
        width * 4
      )
    ).toThrow(tooLarge);
    expect(() => textureFrom(ctx, {} as ImageBitmap, width, 1)).toThrow(
      tooLarge
    );
  });

  it("rejects, rather than throws, when it cannot encode", async () => {
    // The setup of the tests replaces both methods: the ones of the class.
    let Original!: typeof JsiSkImage;
    jest.isolateModules(() => {
      Original = require("../JsiSkImage").JsiSkImage;
    });
    expect(Original).not.toBe(JsiSkImage);
    const { encodeToBytes, encodeToBase64 } = Original.prototype;
    const image = {} as JsiSkImage;
    const unsupported = { name: "NotSupportedError" };
    const bytes = encodeToBytes.call(image);
    await expect(bytes).rejects.toMatchObject(unsupported);
    const base64 = encodeToBase64.call(image);
    await expect(base64).rejects.toMatchObject(unsupported);
  });
});

describe("saveLayer flags", () => {
  it("starts a layer with what is behind it", async () => {
    const { Skia, canvas, surface } = setupSkia(8, 8);
    const invert = Skia.Paint();
    invert.setColorFilter(
      Skia.ColorFilter.MakeMatrix([
        -1, 0, 0, 0, 1, 0, -1, 0, 0, 1, 0, 0, -1, 0, 1, 0, 0, 0, 1, 0,
      ])
    );
    canvas.clear(Skia.Color("red"));
    // The filter of the paint shows what the layer held.
    canvas.saveLayer(
      invert,
      null,
      null,
      SaveLayerFlag.SaveLayerInitWithPrevious
    );
    canvas.restore();
    expect(await pixelAt(surface, 4, 4)).toEqual([0, 255, 255, 255]);
  });

  it("throws for a flag it does not support", () => {
    const { canvas } = setupSkia(8, 8);
    expect(() =>
      canvas.saveLayer(
        undefined,
        null,
        null,
        SaveLayerFlag.SaveLayerF16ColorType
      )
    ).toThrow(expect.objectContaining({ name: "NotSupportedError" }));
  });
});

describe("ShapeBlob", () => {
  it("fits many large shapes in the atlas", async () => {
    const { Skia, canvas, surface } = setupSkia();
    const ctx = Reflect.get(canvas, "ctx") as WebContext;
    const setAtlas = jest.spyOn(ctx.module, "_sk_shape_blob_set_atlas");
    // A low limit: the atlas is rasterized on the CPU.
    const limit = 512;
    const { limits } = ctx.device;
    Object.defineProperty(ctx.device, "limits", {
      value: { maxTextureDimension2D: limit },
      configurable: true,
    });
    const blob = Skia.ShapeBlob({ rasterScale: 2 });
    for (let i = 0; i < 60; i++) {
      blob.addCircle(128, 128, 80 + i / 2, Skia.Color("cyan"));
    }
    canvas.drawShapes(blob);
    canvas.drawShapes(blob);
    Object.defineProperty(ctx.device, "limits", {
      value: limits,
      configurable: true,
    });
    expect(setAtlas).toHaveBeenCalledTimes(1);
    const [, , , height] = setAtlas.mock.calls[0];
    expect(height).toBeLessThanOrEqual(limit);
    setAtlas.mockRestore();
    expect(await pixelAt(surface, 128, 128)).toEqual([0, 255, 255, 255]);
    expect(await pixelAt(surface, 2, 2)).toEqual([0, 0, 0, 0]);
  });

  it("does not make the atlas again after a failure", () => {
    const { Skia, canvas } = setupSkia();
    const ctx = Reflect.get(canvas, "ctx") as WebContext;
    const setAtlas = jest
      .spyOn(ctx.module, "_sk_shape_blob_set_atlas")
      .mockReturnValue(0);
    const warn = jest.spyOn(console, "warn").mockImplementation(() => {});
    const blob = Skia.ShapeBlob();
    blob.addCircle(8, 8, 8, Skia.Color("cyan"));
    canvas.drawShapes(blob);
    canvas.drawShapes(blob);
    expect(setAtlas).toHaveBeenCalledTimes(1);
    expect(warn).toHaveBeenCalledTimes(1);
    setAtlas.mockRestore();
    warn.mockRestore();
  });
});

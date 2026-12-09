import fs from "fs";
import path from "path";

import { BlendMode, FontWeight, ImageFormat, PointMode } from "../types";
import type { Skia, SkSurface } from "../types";
import { JsiSkTextStyle } from "../web/JsiSkTextStyle";
import { describeSkipsWasm, itSkipsWasm } from "../../__tests__/setup";

import { setupSkia } from "./setup";

// Every case in this file exercises a value of 0 that is a legitimate input
// (BlendMode.Clear, a JPEG quality of 0, FontWeight.Invisible, a zero stroke
// width, ...). The Web implementation used to test these with a truthiness
// check and silently treat them as "not provided".

const asset = (name: string) =>
  fs.readFileSync(path.resolve(__dirname, "assets", name));

const rgbaAt = async (canvasOwner: SkSurface, x = 0, y = 0) => {
  const image = canvasOwner.makeImageSnapshot();
  const pixels = (await image.readPixels()) as Uint8Array;
  const i = (y * image.width() + x) * 4;
  return Array.from(pixels.slice(i, i + 4));
};

const makeGradientImage = (Skia: Skia, size = 64) => {
  const surface = Skia.Surface.MakeRaster(size, size)!;
  const canvas = surface.getCanvas();
  const paint = Skia.Paint();
  paint.setShader(
    Skia.Shader.MakeLinearGradient(
      { x: 0, y: 0 },
      { x: size, y: size },
      [Skia.Color("red"), Skia.Color("green"), Skia.Color("blue")],
      null,
      0
    )
  );
  canvas.drawRect(Skia.XYWHRect(0, 0, size, size), paint);
  surface.flush();
  return surface.makeImageSnapshot();
};

describe("Zero is a valid value", () => {
  describe("Canvas", () => {
    it("drawColor honors BlendMode.Clear", async () => {
      const { Skia, surface, canvas } = setupSkia(4, 4);
      canvas.drawColor(Skia.Color("red"));
      canvas.drawColor(Skia.Color("blue"), BlendMode.Clear);
      surface.flush();
      expect(await rgbaAt(surface)).toEqual([0, 0, 0, 0]);
    });

    // The mode of a patch and an atlas combines their colors with the shader
    // (or the atlas): with BlendMode.Clear, they draw nothing.
    it("drawPatch forwards BlendMode.Clear", async () => {
      const { Skia, canvas, surface } = setupSkia(4, 4);
      // A patch over the whole canvas: its four corners and the control
      // points of its edges, clockwise from the top left.
      const cubics = [
        [0, 0],
        [1, 0],
        [3, 0],
        [4, 0],
        [4, 1],
        [4, 3],
        [4, 4],
        [3, 4],
        [1, 4],
        [0, 4],
        [0, 3],
        [0, 1],
      ].map(([x, y]) => ({ x, y }));
      canvas.drawPatch(
        cubics,
        [
          Skia.Color("red"),
          Skia.Color("green"),
          Skia.Color("blue"),
          Skia.Color("white"),
        ],
        null,
        BlendMode.Clear,
        Skia.Paint()
      );
      surface.flush();
      expect(await rgbaAt(surface, 2, 2)).toEqual([0, 0, 0, 0]);
    });

    it("drawAtlas forwards BlendMode.Clear", async () => {
      const { Skia, canvas, surface } = setupSkia(4, 4);
      const image = makeGradientImage(Skia, 8);
      canvas.drawAtlas(
        image,
        [Skia.XYWHRect(0, 0, 8, 8)],
        [Skia.RSXform(1, 0, 0, 0)],
        Skia.Paint(),
        BlendMode.Clear,
        [Skia.Color("red")]
      );
      surface.flush();
      expect(await rgbaAt(surface, 2, 2)).toEqual([0, 0, 0, 0]);
    });

    it("drawPatch works with omitted optional arguments", () => {
      const { Skia, canvas } = setupSkia(4, 4);
      const cubics = Array.from({ length: 12 }, (_, i) => ({ x: i, y: i }));
      expect(() => {
        canvas.drawPatch(cubics);
        canvas.drawPatch(cubics, [
          Skia.Color("red"),
          Skia.Color("green"),
          Skia.Color("blue"),
          Skia.Color("white"),
        ]);
        canvas.drawPatch(cubics, null, null, BlendMode.Clear);
      }).not.toThrow();
    });

    it("drawPoints does not throw on empty points array", () => {
      const { Skia, canvas } = setupSkia(4, 4);
      const paint = Skia.Paint();
      expect(() => {
        canvas.drawPoints(PointMode.Points, [], paint);
      }).not.toThrow();
    });
  });

  describe("Image", () => {
    // Encoding: not on skia-wasm yet.
    itSkipsWasm("encodeToBytes honors a quality of 0", async () => {
      const { Skia } = setupSkia();
      const image = makeGradientImage(Skia);
      const lowest = await image.encodeToBytes(ImageFormat.JPEG, 0);
      const highest = await image.encodeToBytes(ImageFormat.JPEG, 100);
      // Quality 0 used to be dropped and fall back to the encoder default,
      // which produced the same bytes as quality 100.
      expect(lowest.byteLength).toBeLessThan(highest.byteLength);
    });
  });

  // JsiSkTextStyle.toTextStyle builds CanvasKit's text style.
  describeSkipsWasm("TextStyle", () => {
    it("keeps FontWeight.Invisible", () => {
      const style = JsiSkTextStyle.toTextStyle({
        fontStyle: { weight: FontWeight.Invisible },
      });
      expect(style.fontStyle?.weight).toEqual({ value: FontWeight.Invisible });
    });

    it("keeps zero-valued enums", () => {
      const style = JsiSkTextStyle.toTextStyle({
        decorationStyle: 0,
        textBaseline: 0,
        fontStyle: { slant: 0, width: 1 },
      });
      expect(style.decorationStyle).toEqual({ value: 0 });
      expect(style.textBaseline).toEqual({ value: 0 });
      expect(style.fontStyle?.slant).toEqual({ value: 0 });
      expect(style.fontStyle?.width).toEqual({ value: 1 });
    });

    it("leaves unset fields undefined", () => {
      const style = JsiSkTextStyle.toTextStyle({ fontStyle: {} });
      expect(style.decorationStyle).toBeUndefined();
      expect(style.textBaseline).toBeUndefined();
      expect(style.fontStyle?.slant).toBeUndefined();
      expect(style.fontStyle?.weight).toBeUndefined();
      expect(style.fontStyle?.width).toBeUndefined();
    });
  });

  describe("Skottie", () => {
    it("getTextSlot reports zero-valued numeric fields", () => {
      const { Skia } = setupSkia();
      const json = fs.readFileSync(
        path.resolve(
          __dirname,
          "../../renderer/__tests__/e2e/setup/skottie/basic_slots.json"
        ),
        "utf8"
      );
      const animation = Skia.Skottie.Make(json, {
        "NotoSerif": Skia.Data.fromBytes(
          new Uint8Array(asset("NotoSansSC-Regular.otf"))
        ),
        "img_0.png": Skia.Data.fromBytes(new Uint8Array(asset("oslo.jpg"))),
      });
      const slot = animation.getTextSlot("TextSource");
      expect(slot).not.toBeNull();
      // The slot in this animation has no stroke and no line shift: both are
      // 0 and used to be omitted from the result.
      expect(slot!.strokeWidth).toBe(0);
      expect(slot!.lineShift).toBe(0);
      expect(slot!.textSize).toBeGreaterThan(0);
    });
  });
});

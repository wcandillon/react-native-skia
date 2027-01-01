import React from "react";

import { drawOnNode, importSkia } from "../../../renderer/__tests__/setup";
import { Box, BoxShadow, Fill, TextPath } from "../../../renderer/components";
import { BlurStyle } from "../../types";
import type { SkSurface } from "../../types";

const pixelAt = async (surface: SkSurface, x: number, y: number) =>
  Array.from(
    await surface.makeImageSnapshot().readPixels(x, y, {
      width: 1,
      height: 1,
      colorType: 4,
      alphaType: 3,
    })
  );

// What Skia represents as null, and is not a failure: it draws nothing, or
// changes nothing, as on native.
describe("Empty objects", () => {
  it("draws the shadows of a box without a blur", async () => {
    const { rect } = importSkia();
    const surface = await drawOnNode(
      <>
        <Fill color="white" />
        <Box box={rect(100, 100, 100, 100)} color="blue">
          <BoxShadow dx={50} dy={0} blur={0} color="red" />
          <BoxShadow dx={20} dy={0} blur={0} color="lime" inner />
        </Box>
      </>
    );
    expect(await pixelAt(surface, 225, 150)).toEqual([255, 0, 0, 255]);
    // Sharp: the pixel after its edge has none of it.
    expect(await pixelAt(surface, 251, 150)).toEqual([255, 255, 255, 255]);
    expect(await pixelAt(surface, 110, 150)).toEqual([0, 255, 0, 255]);
    expect(await pixelAt(surface, 150, 150)).toEqual([0, 0, 255, 255]);
  });

  it("clears the mask filter of a paint with a blur of 0", () => {
    const { Skia } = importSkia();
    const filter = Skia.MaskFilter.MakeBlur(BlurStyle.Normal, 0, true);
    const paint = Skia.Paint();
    expect(() => paint.setMaskFilter(filter)).not.toThrow();
    filter.dispose();
    expect(() => paint.setMaskFilter(filter)).toThrow("was disposed");
  });

  it("draws a text path without glyphs", async () => {
    const { Skia } = importSkia();
    const font = Skia.Font(undefined, 32);
    const line = Skia.Path.MakeFromSVGString("M 0 100 L 500 100")!;
    const surface = await drawOnNode(
      <>
        <Fill color="red" />
        <TextPath path={line} text="" font={font} />
        <TextPath path={Skia.Path.Make()} text="hello" font={font} />
      </>
    );
    expect(await pixelAt(surface, 100, 100)).toEqual([255, 0, 0, 255]);
  });

  it("makes and draws text blobs without glyphs", () => {
    const { Skia } = importSkia();
    const font = Skia.Font(undefined, 32);
    const paint = Skia.Paint();
    const canvas = Skia.Surface.MakeOffscreen(8, 8)!.getCanvas();
    const blobs = [
      Skia.TextBlob.MakeFromText("", font),
      Skia.TextBlob.MakeFromGlyphs([], font),
      Skia.TextBlob.MakeFromRSXform("", [], font),
      Skia.TextBlob.MakeFromRSXformGlyphs([], [], font),
    ];
    blobs.forEach((blob) => {
      expect(() => canvas.drawTextBlob(blob, 0, 0, paint)).not.toThrow();
      blob.dispose();
      expect(() => canvas.drawTextBlob(blob, 0, 0, paint)).toThrow(
        "was disposed"
      );
    });
  });
});

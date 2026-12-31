import fs from "fs";
import path from "path";

import React from "react";

import {
  Circle,
  Fill,
  ImageFormat,
  LoadSkiaHeadless,
  LoadSkiaViaCanvasKitHeadless,
  drawOffscreen,
  getSkiaExports,
  makeOffscreenSurface,
} from "..";

// Headless rendering on skia-wasm and Dawn, with its own codecs.
describe("Headless on Graphite", () => {
  beforeAll(async () => {
    expect(() => getSkiaExports()).toThrow("await LoadSkiaHeadless() first");
    await LoadSkiaHeadless();
  }, 60000);

  it("draws React elements and encodes them", async () => {
    // Again: a no-op, which keeps the same API.
    const { Skia } = getSkiaExports();
    await LoadSkiaHeadless();
    expect(getSkiaExports().Skia === Skia).toBe(true);

    const surface = makeOffscreenSurface(64, 64);
    const image = await drawOffscreen(
      surface,
      <>
        <Fill color="white" />
        <Circle cx={32} cy={32} r={16} color="red" />
      </>
    );
    const pixels = await image.readPixels(32, 32, {
      ...image.getImageInfo(),
      width: 1,
      height: 1,
    });
    expect(Array.from(pixels!)).toEqual([255, 0, 0, 255]);

    // PNG by default, and it decodes back to the same pixels.
    const png = await image.encodeToBytes();
    expect(Array.from(png.slice(0, 4))).toEqual([0x89, 0x50, 0x4e, 0x47]);
    const decoded = Skia.Image.MakeFromEncoded(Skia.Data.fromBytes(png));
    expect([decoded.width(), decoded.height()]).toEqual([64, 64]);
    const same = Buffer.from((await decoded.readPixels()) as Uint8Array).equals(
      Buffer.from((await image.readPixels()) as Uint8Array)
    );
    expect(same).toBe(true);

    const jpeg = await image.encodeToBytes(ImageFormat.JPEG, 80);
    expect(Array.from(jpeg.slice(0, 2))).toEqual([0xff, 0xd8]);
    const base64 = await image.encodeToBase64(ImageFormat.WEBP, 80);
    expect(Buffer.from(base64, "base64").toString("latin1", 8, 12)).toBe(
      "WEBP"
    );
  });

  it("refuses another backend once loaded", async () => {
    await expect(LoadSkiaViaCanvasKitHeadless()).rejects.toThrow(
      "already uses Graphite"
    );
  });

  it("decodes a file, and rejects what is not an image", async () => {
    const { Skia } = getSkiaExports();
    const file = path.resolve(
      __dirname,
      "../../skia/__tests__/assets/oslo.jpg"
    );
    const image = await Skia.Image.MakeFromEncodedAsync(
      Skia.Data.fromBytes(new Uint8Array(fs.readFileSync(file)))
    );
    expect(image.width()).toBeGreaterThan(0);
    const junk = Skia.Data.fromBytes(new Uint8Array([1, 2, 3]));
    expect(() => Skia.Image.MakeFromEncoded(junk)).toThrow("not an image");
    await expect(Skia.Image.MakeFromEncodedAsync(junk)).rejects.toThrow(
      "Could not decode the image"
    );
  });
});

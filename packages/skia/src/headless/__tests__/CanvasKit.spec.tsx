import React from "react";

import {
  Circle,
  Fill,
  LoadSkiaHeadless,
  drawOffscreen,
  getSkiaExports,
  makeOffscreenSurface,
} from "..";

// A project without the optional packages.
jest.mock("skia-wasm", () => {
  throw new Error("Cannot find module 'skia-wasm'");
});
jest.mock("webgpu", () => {
  throw new Error("Cannot find module 'webgpu'");
});

// Headless rendering as a Node program does it by default: on CanvasKit.
describe("Headless on CanvasKit", () => {
  it("doesn't replace graphite when its packages are missing", async () => {
    const load = LoadSkiaHeadless({ backend: "graphite" });
    await expect(load).rejects.toThrow("npm install skia-wasm webgpu");
    await expect(load).rejects.toThrow("LoadSkiaHeadless() without a backend");
    expect(() => getSkiaExports()).toThrow("await LoadSkiaHeadless() first");
  });

  it("draws without the optional packages", async () => {
    // Together: they share one API.
    await Promise.all([LoadSkiaHeadless(), LoadSkiaHeadless()]);
    const { Skia } = getSkiaExports();
    await LoadSkiaHeadless({ backend: "canvaskit" });
    expect(getSkiaExports().Skia === Skia).toBe(true);

    const image = await drawOffscreen(
      makeOffscreenSurface(64, 64),
      <>
        <Fill color="white" />
        <Circle cx={32} cy={32} r={16} color="red" />
      </>
    );
    const png = await image.encodeToBytes();
    expect(Array.from(png.slice(0, 4))).toEqual([0x89, 0x50, 0x4e, 0x47]);
    const decoded = Skia.Image.MakeFromEncoded(Skia.Data.fromBytes(png))!;
    const pixels = await decoded.readPixels(32, 32, {
      ...decoded.getImageInfo(),
      width: 1,
      height: 1,
    });
    expect(Array.from(pixels!)).toEqual([255, 0, 0, 255]);
  });

  it("refuses another backend once loaded", async () => {
    await expect(LoadSkiaHeadless({ backend: "graphite" })).rejects.toThrow(
      "already uses canvaskit"
    );
  });
});

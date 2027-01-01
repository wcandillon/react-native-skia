import React from "react";

import {
  AlphaType,
  Circle,
  ColorType,
  Fill,
  Image,
  LoadSkiaCPUHeadless,
  LoadSkiaHeadless,
  drawOffscreen,
  getSkiaExports,
  makeOffscreenSurface,
} from "..";

// A project that only installs skia-wasm.
jest.mock("webgpu", () => {
  throw new Error("Cannot find module 'webgpu'");
});

const pixel = {
  width: 1,
  height: 1,
  colorType: ColorType.RGBA_8888,
  alphaType: AlphaType.Unpremul,
};

describe("Headless on the CPU", () => {
  it("doesn't replace Graphite when webgpu is missing", async () => {
    const load = LoadSkiaHeadless();
    await expect(load).rejects.toThrow("npm install webgpu");
    await expect(load).rejects.toThrow("LoadSkiaCPUHeadless()");
    expect(() => getSkiaExports()).toThrow("await LoadSkiaHeadless() first");
  }, 60000);

  it("draws and encodes without webgpu", async () => {
    // Together: they share one API.
    await Promise.all([LoadSkiaCPUHeadless(), LoadSkiaCPUHeadless()]);
    const { Skia } = getSkiaExports();
    await LoadSkiaCPUHeadless();
    expect(getSkiaExports().Skia === Skia).toBe(true);
    expect(Skia.gpu.isAvailable).toBe(false);

    const blue = Skia.Image.MakeRaster(
      pixel,
      Skia.Data.fromBytes(new Uint8Array([0, 0, 255, 255])),
      4
    );
    const image = await drawOffscreen(
      makeOffscreenSurface(64, 64),
      <>
        <Fill color="white" />
        <Circle cx={32} cy={32} r={16} color="red" />
        <Image image={blue} x={0} y={0} width={8} height={8} />
      </>
    );
    const png = await image.encodeToBytes();
    expect(Array.from(png.slice(0, 4))).toEqual([0x89, 0x50, 0x4e, 0x47]);
    const decoded = Skia.Image.MakeFromEncoded(Skia.Data.fromBytes(png))!;
    const red = await decoded.readPixels(32, 32, pixel);
    expect(Array.from(red!)).toEqual([255, 0, 0, 255]);
    const corner = await decoded.readPixels(4, 4, pixel);
    expect(Array.from(corner!)).toEqual([0, 0, 255, 255]);
  }, 60000);

  it("refuses another backend once loaded", async () => {
    await expect(LoadSkiaHeadless()).rejects.toThrow("already uses the CPU");
  });
});

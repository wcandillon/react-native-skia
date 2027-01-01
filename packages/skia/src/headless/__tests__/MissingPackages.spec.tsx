import React from "react";

import {
  Fill,
  LoadSkiaCPUHeadless,
  LoadSkiaHeadless,
  drawOffscreen,
  getSkiaExports,
  makeOffscreenSurface,
} from "..";
import { LoadSkiaWeb } from "../../web/LoadSkiaWeb";

// A project without the optional packages.
jest.mock("skia-wasm", () => {
  throw new Error("Cannot find module 'skia-wasm'");
});
jest.mock("webgpu", () => {
  throw new Error("Cannot find module 'webgpu'");
});

describe("Headless without skia-wasm", () => {
  it("says what to install", async () => {
    const message = 'install it with "npm install skia-wasm"';
    await expect(LoadSkiaHeadless()).rejects.toThrow(message);
    await expect(LoadSkiaCPUHeadless()).rejects.toThrow(message);
    expect(() => getSkiaExports()).toThrow("await LoadSkiaHeadless() first");
  });

  // Programs from before these functions.
  it("still draws with CanvasKit after LoadSkiaWeb()", async () => {
    await LoadSkiaWeb();
    const image = await drawOffscreen(
      makeOffscreenSurface(1, 1),
      <Fill color="red" />
    );
    expect(Array.from((await image.readPixels())!)).toEqual([255, 0, 0, 255]);
    await expect(LoadSkiaCPUHeadless()).rejects.toThrow(
      "already uses CanvasKit"
    );
  });
});

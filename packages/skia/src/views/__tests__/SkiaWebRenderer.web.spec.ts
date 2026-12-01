/**
 * @jest-environment jsdom
 */
import "./web-setup-globals";
import {
  SkiaSurfaceUnavailableError,
  isSkiaError,
} from "../../skia/types/Errors";
import { WebGPURenderer, getWebContext } from "../SkiaWebRenderer";

import {
  BLUE,
  PreferredCanvasFormat,
  RED,
  TRANSPARENT,
  canvasSize,
  contextOf,
  display,
  getSkia,
  installWebEnvironment,
  loadSkia,
  makePicture,
  readCanvas,
  resetWebEnvironment,
  withoutWebGPU,
} from "./web-setup";

// The renderer of a web view, on the real skia-wasm: each frame draws into
// the current texture of the element's WebGPU context.

beforeAll(async () => {
  installWebEnvironment();
  await loadSkia();
});

beforeEach(resetWebEnvironment);

const makeCanvas = () => {
  const canvas = document.createElement("canvas");
  document.body.appendChild(canvas);
  return canvas;
};

const flushMicrotasks = () =>
  new Promise<void>((resolve) => queueMicrotask(resolve));

describe("WebGPURenderer", () => {
  // Apps show an empty state for these errors, so they are recognized by
  // their class and name, whatever their message says.
  it("throws a SkiaSurfaceUnavailableError without a WebGPU context", () => {
    const canvas = makeCanvas();
    withoutWebGPU.add(canvas);
    let error: unknown = null;
    try {
      new WebGPURenderer(canvas, () => {});
    } catch (e) {
      error = e;
    }
    expect(error).toBeInstanceOf(SkiaSurfaceUnavailableError);
    expect((error as SkiaSurfaceUnavailableError).context).toBe("webgpu");
    expect(isSkiaError(error, "SkiaSurfaceUnavailableError")).toBe(true);
    canvas.remove();
  });

  it("uses one web context per loaded module", () => {
    expect(getWebContext()).toBe(getWebContext());
    expect(getWebContext().sk).toBe(global.SkiaWasm);
  });

  it("configures the context on skia-wasm's device once the element is measured", () => {
    const canvas = makeCanvas();
    const renderer = new WebGPURenderer(canvas, () => {});
    const context = contextOf(canvas);
    // Nothing to draw on yet: the caller keeps its frame.
    expect(context.configure).not.toHaveBeenCalled();
    expect(renderer.draw([makePicture("red")])).toBe(false);
    expect(context.getCurrentTexture).not.toHaveBeenCalled();
    expect(renderer.makeImageSnapshot([makePicture("red")])).toBeNull();

    canvasSize.width = 16;
    canvasSize.height = 8;
    display.pixelDensity = 2;
    renderer.onResize();
    expect(canvas.width).toBe(32);
    expect(canvas.height).toBe(16);
    expect(context.configure).toHaveBeenCalledTimes(1);
    expect(context.configure).toHaveBeenCalledWith({
      device: global.SkiaWasm.device,
      format: PreferredCanvasFormat,
      usage:
        GPUTextureUsage.RENDER_ATTACHMENT |
        GPUTextureUsage.TEXTURE_BINDING |
        GPUTextureUsage.COPY_SRC,
      alphaMode: "premultiplied",
    });

    // A new size keeps the configuration: the next texture has the new size.
    canvasSize.width = 20;
    renderer.onResize();
    expect(canvas.width).toBe(40);
    expect(context.configure).toHaveBeenCalledTimes(1);
    renderer.dispose();
    canvas.remove();
  });

  it("draws the pictures in order, in points, on a cleared texture", async () => {
    canvasSize.width = 16;
    canvasSize.height = 8;
    display.pixelDensity = 2;
    const canvas = makeCanvas();
    const renderer = new WebGPURenderer(canvas, () => {});

    const red = makePicture("red");
    const blue = makePicture("blue", { x: 0, y: 0, width: 4, height: 4 });
    expect(renderer.draw([red, blue])).toBe(true);
    let pixels = await readCanvas(canvas);
    expect(pixels.width).toBe(32);
    expect(pixels.height).toBe(16);
    // 4 points are 8 pixels.
    expect(pixels.at(7, 7)).toEqual(BLUE);
    expect(pixels.at(8, 8)).toEqual(RED);
    expect(pixels.at(31, 15)).toEqual(RED);

    // Each frame replaces the previous one, transparent pixels included.
    expect(renderer.draw([blue])).toBe(true);
    pixels = await readCanvas(canvas);
    expect(pixels.at(0, 0)).toEqual(BLUE);
    expect(pixels.at(31, 15)).toEqual(TRANSPARENT);
    expect(contextOf(canvas).getCurrentTexture).toHaveBeenCalledTimes(2);

    renderer.dispose();
    canvas.remove();
  });

  it("makes snapshots of a frame in an offscreen surface", async () => {
    canvasSize.width = 16;
    canvasSize.height = 8;
    display.pixelDensity = 2;
    const canvas = makeCanvas();
    const renderer = new WebGPURenderer(canvas, () => {});
    const frame = [
      makePicture("red"),
      makePicture("blue", { x: 4, y: 2, width: 4, height: 4 }),
    ];

    const image = renderer.makeImageSnapshot(frame)!;
    expect(image.width()).toBe(32);
    expect(image.height()).toBe(16);
    // The snapshot leaves the canvas alone.
    expect(contextOf(canvas).getCurrentTexture).not.toHaveBeenCalled();

    // A rect is in points.
    const part = renderer.makeImageSnapshot(frame, {
      x: 4,
      y: 2,
      width: 4,
      height: 4,
    })!;
    expect(part.width()).toBe(8);
    expect(part.height()).toBe(8);
    const Skia = getSkia();
    const surface = Skia.Surface.MakeOffscreen(8, 8)!;
    surface.getCanvas().drawImage(part, 0, 0);
    surface.flush();
    const pixels = await surface.makeImageSnapshot().readPixels();
    expect(Array.from(pixels!.subarray(0, 4))).toEqual(BLUE);
    surface.dispose();
    image.dispose();
    part.dispose();
    renderer.dispose();
    canvas.remove();
  });

  // dispose() runs from a layout effect cleanup, which React also runs on an
  // element it keeps (StrictMode, a hidden Activity).
  it("frees the element on dispose only once it is no longer rendered", async () => {
    canvasSize.width = 16;
    canvasSize.height = 8;
    const canvas = makeCanvas();
    const first = new WebGPURenderer(canvas, () => {});
    const context = contextOf(canvas);
    first.draw([makePicture("red")]);

    // The element is still in the document: its frame stays.
    first.dispose();
    await flushMicrotasks();
    expect(context.unconfigure).not.toHaveBeenCalled();
    expect(canvas.width).toBe(16);
    expect((await readCanvas(canvas)).at(0, 0)).toEqual(RED);

    // Out of the document, but taken over by another renderer before the
    // check: left alone too.
    const second = new WebGPURenderer(canvas, () => {});
    canvas.remove();
    first.dispose();
    await flushMicrotasks();
    expect(context.unconfigure).not.toHaveBeenCalled();

    // Out of the document and in nobody's hands: freed.
    second.dispose();
    await flushMicrotasks();
    expect(context.unconfigure).toHaveBeenCalledTimes(1);
    expect(canvas.width).toBe(0);
    expect(canvas.height).toBe(0);
  });
});

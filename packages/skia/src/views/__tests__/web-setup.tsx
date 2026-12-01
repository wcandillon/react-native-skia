/* global HTMLCanvasElement */
/// <reference types="@webgpu/types" />
// The web views draw with the real skia-wasm on Dawn (the webgpu package):
// only the DOM side is a test double. A <canvas> element gets a fake
// GPUCanvasContext whose current texture is a real GPUTexture of the device
// skia-wasm draws with, so a frame really draws and can be read back. jsdom
// has no layout, so the element's size, the display density, the
// ResizeObserver and matchMedia are doubles too.
//
// Import "./web-setup-globals" before anything that loads skia-wasm: jsdom
// has no TextEncoder.
import { act } from "react";

import { loadSkiaOnNode } from "../../__tests__/LoadSkiaNode";
import { JsiSkApi } from "../../skia/web";
import type { SkRect } from "../../skia/types";

type ResizeObserverCallback = (
  entries: Array<{
    target: Element;
    contentRect: { left: number; top: number; width: number; height: number };
  }>
) => void;

export const resizeObservers: ResizeObserverMock[] = [];

export class ResizeObserverMock {
  targets: Element[] = [];
  constructor(public callback: ResizeObserverCallback) {
    resizeObservers.push(this);
  }
  observe(target: Element) {
    this.targets.push(target);
  }
  unobserve(target: Element) {
    this.targets = this.targets.filter((t) => t !== target);
  }
  disconnect() {
    this.targets = [];
  }
}

// The CSS size of every canvas element, in points.
export const canvasSize = { width: 0, height: 0 };

export const display = { pixelDensity: 1 };
export const mediaQueryListeners: Array<() => void> = [];

export const PreferredCanvasFormat: GPUTextureFormat = "rgba8unorm";

/**
 * A GPUCanvasContext: a texture per frame, of the element's size in pixels,
 * on the configured device. The last texture handed out is what the canvas
 * shows; sizing the element or unconfiguring the context clears it.
 */
export class FakeGPUCanvasContext {
  configuration: GPUCanvasConfiguration | null = null;
  // What the canvas shows, if anything.
  texture: GPUTexture | null = null;

  configure = jest.fn((configuration: GPUCanvasConfiguration) => {
    this.configuration = configuration;
  });

  unconfigure = jest.fn(() => {
    this.configuration = null;
    this.clear();
  });

  getCurrentTexture = jest.fn(() => {
    const { configuration, canvas } = this;
    if (configuration === null) {
      throw new Error("InvalidStateError: the context is not configured");
    }
    this.clear();
    this.texture = configuration.device.createTexture({
      size: [canvas.width, canvas.height],
      format: configuration.format,
      usage: (configuration.usage ?? 0) | GPUTextureUsage.COPY_SRC,
    });
    return this.texture;
  });

  constructor(readonly canvas: HTMLCanvasElement) {}

  clear() {
    this.texture?.destroy();
    this.texture = null;
  }
}

// A canvas element is bound to one context for life.
const contexts = new WeakMap<HTMLCanvasElement, FakeGPUCanvasContext>();
// Elements that give no WebGPU context (bound to another kind, say).
export const withoutWebGPU = new WeakSet<HTMLCanvasElement>();

function getContextMock(this: HTMLCanvasElement, kind: string) {
  if (kind !== "webgpu" || withoutWebGPU.has(this)) {
    return null;
  }
  let ctx = contexts.get(this);
  if (!ctx) {
    ctx = new FakeGPUCanvasContext(this);
    contexts.set(this, ctx);
  }
  return ctx;
}

// The WebGPU context of a view's element.
export const contextOf = (canvas: HTMLCanvasElement) => {
  const ctx = contexts.get(canvas);
  if (!ctx) {
    throw new Error("The canvas has no WebGPU context");
  }
  return ctx;
};

export interface Pixels {
  width: number;
  height: number;
  /** The RGBA bytes of the pixel at (x, y), in pixels. */
  at(x: number, y: number): number[];
}

const makePixels = (
  width: number,
  height: number,
  data: Uint8Array
): Pixels => ({
  width,
  height,
  at: (x: number, y: number) => {
    const i = (y * width + x) * 4;
    return Array.from(data.subarray(i, i + 4));
  },
});

/** Reads back what the canvas shows (transparent pixels when nothing). */
export const readCanvas = async (canvas: HTMLCanvasElement) => {
  const { width, height } = canvas;
  const { texture, configuration } = contextOf(canvas);
  if (texture === null || configuration === null) {
    return makePixels(width, height, new Uint8Array(width * height * 4));
  }
  const { device } = configuration;
  const w = texture.width;
  const h = texture.height;
  // Rows of a copy are aligned to 256 bytes.
  const bytesPerRow = Math.ceil((w * 4) / 256) * 256;
  const buffer = device.createBuffer({
    size: bytesPerRow * h,
    usage: GPUBufferUsage.COPY_DST | GPUBufferUsage.MAP_READ,
  });
  const encoder = device.createCommandEncoder();
  encoder.copyTextureToBuffer({ texture }, { buffer, bytesPerRow }, [w, h]);
  device.queue.submit([encoder.finish()]);
  await buffer.mapAsync(GPUMapMode.READ);
  const rows = new Uint8Array(buffer.getMappedRange());
  const data = new Uint8Array(w * h * 4);
  for (let y = 0; y < h; y++) {
    data.set(
      rows.subarray(y * bytesPerRow, y * bytesPerRow + w * 4),
      y * w * 4
    );
  }
  buffer.unmap();
  buffer.destroy();
  return makePixels(w, h, data);
};

export const RED = [255, 0, 0, 255];
export const BLUE = [0, 0, 255, 255];
export const TRANSPARENT = [0, 0, 0, 0];

let SkiaApi: ReturnType<typeof JsiSkApi> | null = null;

/** Loads skia-wasm on Dawn: call it from beforeAll. */
export const loadSkia = async () => {
  await loadSkiaOnNode();
  SkiaApi = JsiSkApi(global.SkiaWasm);
};

export const getSkia = () => {
  if (SkiaApi === null) {
    throw new Error("Call loadSkia() from beforeAll first");
  }
  return SkiaApi;
};

/** A picture that fills `rect` (in points, everything by default). */
export const makePicture = (color: string, rect?: SkRect) => {
  const Skia = getSkia();
  const recorder = Skia.PictureRecorder();
  const canvas = recorder.beginRecording();
  const paint = Skia.Paint();
  paint.setColor(Skia.Color(color));
  canvas.drawRect(rect ?? { x: 0, y: 0, width: 10000, height: 10000 }, paint);
  const picture = recorder.finishRecordingAsPicture();
  paint.dispose();
  recorder.dispose();
  return picture;
};

export const installWebEnvironment = () => {
  Object.defineProperty(HTMLCanvasElement.prototype, "clientWidth", {
    configurable: true,
    get: () => canvasSize.width,
  });
  Object.defineProperty(HTMLCanvasElement.prototype, "clientHeight", {
    configurable: true,
    get: () => canvasSize.height,
  });
  // eslint-disable-next-line @typescript-eslint/no-explicit-any
  HTMLCanvasElement.prototype.getContext = getContextMock as any;
  // jsdom has no layout, so every element reports no box. Report one unless
  // the element is out of the document or under display: none, which is what
  // tells a rendered element from a hidden one in a browser.
  HTMLCanvasElement.prototype.getClientRects = function (
    this: HTMLCanvasElement
  ) {
    let rendered = this.isConnected;
    for (
      let element: HTMLElement | null = this;
      rendered && element;
      element = element.parentElement
    ) {
      rendered = element.style.display !== "none";
    }
    // eslint-disable-next-line @typescript-eslint/no-explicit-any
    return (rendered ? [{}] : []) as any;
  };
  // Sizing a canvas (even to the same value) clears what it shows.
  for (const dimension of ["width", "height"] as const) {
    const descriptor = Object.getOwnPropertyDescriptor(
      HTMLCanvasElement.prototype,
      dimension
    )!;
    Object.defineProperty(HTMLCanvasElement.prototype, dimension, {
      configurable: true,
      get: descriptor.get,
      set(this: HTMLCanvasElement, value: number) {
        descriptor.set!.call(this, value);
        contexts.get(this)?.clear();
      },
    });
  }
  Object.defineProperty(window, "devicePixelRatio", {
    configurable: true,
    get: () => display.pixelDensity,
  });
  Object.defineProperty(window.navigator, "gpu", {
    configurable: true,
    value: { getPreferredCanvasFormat: () => PreferredCanvasFormat },
  });
  window.matchMedia = ((query: string) => ({
    query,
    addEventListener: (_type: string, cb: () => void) => {
      mediaQueryListeners.push(cb);
    },
    removeEventListener: (_type: string, cb: () => void) => {
      const index = mediaQueryListeners.indexOf(cb);
      if (index !== -1) {
        mediaQueryListeners.splice(index, 1);
      }
    },
    // eslint-disable-next-line @typescript-eslint/no-explicit-any
  })) as any;
  // eslint-disable-next-line @typescript-eslint/no-explicit-any
  (global as any).ResizeObserver = ResizeObserverMock;
  // eslint-disable-next-line @typescript-eslint/no-explicit-any
  (global as any).IS_REACT_ACT_ENVIRONMENT = true;
};

export const resetWebEnvironment = () => {
  resizeObservers.length = 0;
  mediaQueryListeners.length = 0;
  canvasSize.width = 0;
  canvasSize.height = 0;
  display.pixelDensity = 1;
};

// Delivers a ResizeObserver entry for the current canvas size.
export const deliverResize = () => {
  const observer = resizeObservers[resizeObservers.length - 1];
  act(() => {
    observer.callback([
      {
        target: observer.targets[0],
        contentRect: {
          left: 0,
          top: 0,
          width: canvasSize.width,
          height: canvasSize.height,
        },
      },
    ]);
  });
};

// Lets pending microtasks (draw flushes, deferred disposals) run.
export const flushMicrotasks = () => act(async () => {});

// Lets pending zero-delay timers run too.
export const flushTimers = () =>
  act(() => new Promise((resolve) => setTimeout(resolve, 0)));

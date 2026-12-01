/* global HTMLCanvasElement, ResizeObserver, MediaQueryList */
/// <reference types="@webgpu/types" />
import type { RefObject } from "react";
import { useLayoutEffect, useRef } from "react";
import type { LayoutChangeEvent } from "react-native";

import type { SkCanvas, SkRect, SkPicture, SkImage } from "../skia/types";
import { SkiaSurfaceUnavailableError } from "../skia/types/Errors";
import { WebContext } from "../skia/web/Host";
import { JsiSkCanvas } from "../skia/web/JsiSkCanvas";
import { JsiSkImage } from "../skia/web/JsiSkImage";

import type { CanvasStats } from "./types";

// The renderer behind the web view (SkiaView.web): the <canvas> element has a
// WebGPU context on the device skia-wasm draws with, and each frame is drawn
// by Skia Graphite straight into the canvas's current texture.

/** What a view paints: pictures in points, in order, on a cleared canvas. */
export type WebFrame = SkPicture[];

export interface Renderer {
  onResize(): void;
  getSurfaceInfo(): CanvasStats["surface"];
  /**
   * Paints the frame. Returns false when there is nothing to paint on yet
   * (the canvas is unmeasured): the caller keeps the frame for the next
   * opportunity.
   */
  draw(frame: WebFrame): boolean;
  makeImageSnapshot(frame: WebFrame, rect?: SkRect): SkImage | null;
  dispose(): void;
}

let sharedContext: WebContext | undefined;
/** The context of the web API on the module LoadSkiaWeb() loaded. */
export const getWebContext = () => {
  if (!sharedContext || sharedContext.sk !== global.SkiaWasm) {
    sharedContext = new WebContext(global.SkiaWasm);
  }
  return sharedContext;
};

const drawFrame = (canvas: SkCanvas, frame: WebFrame) => {
  for (const picture of frame) {
    canvas.drawPicture(picture);
  }
};

// The renderer in charge of each element. A disposed renderer only frees the
// element's textures if no other renderer took the element over in between.
const owners = new WeakMap<HTMLCanvasElement, Renderer>();

// Whether the element takes part in rendering: it is in the document and no
// ancestor (nor itself) has display: none. An element that isn't has no box.
const isRendered = (canvas: HTMLCanvasElement) =>
  canvas.isConnected && canvas.getClientRects().length > 0;

export class WebGPURenderer implements Renderer {
  private readonly ctx: WebContext;
  private readonly context: GPUCanvasContext;
  private pd = 1;
  // The element's size in pixels.
  private width = 0;
  private height = 0;

  constructor(
    private canvas: HTMLCanvasElement,
    // Kept for a renderer that can lose its surface: a WebGPU canvas keeps
    // its configuration, so this one never asks.
    _requestRedraw: () => void
  ) {
    this.ctx = getWebContext();
    const context = canvas.getContext("webgpu");
    if (!context) {
      throw new SkiaSurfaceUnavailableError(
        "Could not create a WebGPU context",
        "webgpu"
      );
    }
    this.context = context;
    owners.set(canvas, this);
    this.onResize();
  }

  private format: GPUTextureFormat = "bgra8unorm";

  private configure() {
    this.format = navigator.gpu.getPreferredCanvasFormat();
    this.context.configure({
      device: this.ctx.device,
      format: this.format,
      usage:
        GPUTextureUsage.RENDER_ATTACHMENT |
        GPUTextureUsage.TEXTURE_BINDING |
        GPUTextureUsage.COPY_SRC,
      alphaMode: "premultiplied",
    });
  }

  onResize() {
    const { canvas } = this;
    this.pd = window.devicePixelRatio;
    const width = Math.floor(canvas.clientWidth * this.pd);
    const height = Math.floor(canvas.clientHeight * this.pd);
    if (width === this.width && height === this.height) {
      return;
    }
    const configured = this.width !== 0 && this.height !== 0;
    this.width = width;
    this.height = height;
    // Sizing the element clears it; the view repaints after a resize.
    canvas.width = width;
    canvas.height = height;
    if (!configured && width !== 0 && height !== 0) {
      this.configure();
    }
  }

  // The current texture of the element's context, in its configured format.
  getSurfaceInfo(): CanvasStats["surface"] {
    const { width, height, format } = this;
    return width && height
      ? {
          pixelWidth: width,
          pixelHeight: height,
          format,
          bytesPerBuffer: width * height * 4,
        }
      : null;
  }

  draw(frame: WebFrame) {
    const { width, height, pd, ctx } = this;
    if (width === 0 || height === 0) {
      return false;
    }
    const { module } = ctx;
    const texture = module.WebGPU.importJsTexture(
      this.context.getCurrentTexture()
    );
    // Cleared to transparent: each frame replaces the previous one.
    const target = ctx.check(module._sk_frame_begin(texture, 0, 0, 0, 0));
    try {
      const canvas = new JsiSkCanvas(ctx, module._sk_frame_canvas(target));
      canvas.scale(pd, pd);
      drawFrame(canvas, frame);
    } finally {
      module._sk_frame_end(target);
    }
    return true;
  }

  makeImageSnapshot(frame: WebFrame, rect?: SkRect): SkImage | null {
    const { width, height, pd, ctx } = this;
    if (width === 0 || height === 0) {
      return null;
    }
    const { module } = ctx;
    const surface = module._sk_offscreen_new(width, height);
    if (surface === 0) {
      return null;
    }
    try {
      const canvas = new JsiSkCanvas(ctx, module._sk_offscreen_canvas(surface));
      canvas.scale(pd, pd);
      drawFrame(canvas, frame);
      const handle = rect
        ? module._sk_surface_snapshot_rect(
            surface,
            Math.round(rect.x * pd),
            Math.round(rect.y * pd),
            Math.round((rect.x + rect.width) * pd),
            Math.round((rect.y + rect.height) * pd)
          )
        : module._sk_offscreen_snapshot(surface);
      return handle === 0 ? null : new JsiSkImage(ctx, handle);
    } finally {
      module._sk_unref(surface);
    }
  }

  dispose(): void {
    this.width = 0;
    this.height = 0;
    const { canvas, context } = this;
    // Free the element's textures: a canvas that stays in the document
    // without a renderer, hidden in an Activity say, would otherwise keep
    // full-size ones. The next renderer's onResize() sizes it again.
    //
    // Only once it is known not to be on screen, though. dispose() runs from
    // a layout effect cleanup, which React also runs when it hides an
    // Activity, right before it sets display: none on the subtree, and an app
    // can keep that subtree displayed (as a backdrop under the screen that
    // covers it): clearing it there would blank a canvas the user still sees.
    // So the check waits for the commit to be over, and leaves the frame
    // alone if the element is still rendered or if another renderer has taken
    // it over (StrictMode's effect re-run).
    queueMicrotask(() => {
      if (owners.get(canvas) !== this || isRendered(canvas)) {
        return;
      }
      owners.delete(canvas);
      context.unconfigure();
      canvas.width = 0;
      canvas.height = 0;
    });
  }
}

// Mirrors the event react-native-web synthesizes for onLayout.
export const makeLayoutEvent = (
  x: number,
  y: number,
  width: number,
  height: number
): LayoutChangeEvent => ({
  timeStamp: Date.now(),
  nativeEvent: { layout: { x, y, width, height } },
  currentTarget: 0,
  target: 0,
  dispatchConfig: { registrationName: "onLayout" },
  bubbles: false,
  cancelable: false,
  defaultPrevented: false,
  eventPhase: 0,
  isDefaultPrevented() {
    throw new Error("Method not supported on web.");
  },
  isPropagationStopped() {
    throw new Error("Method not supported on web.");
  },
  persist() {
    throw new Error("Method not supported on web.");
  },
  preventDefault() {
    throw new Error("Method not supported on web.");
  },
  stopPropagation() {
    throw new Error("Method not supported on web.");
  },
  isTrusted: true,
  type: "",
});

export interface WebRendererHost {
  /**
   * Paints the view's current content, if any, on a renderer that just got
   * (or got back) a surface: after a resize, a density change or a restored
   * context.
   */
  paint: (renderer: Renderer) => void;
  onLayout?: (event: LayoutChangeEvent) => void;
}

/**
 * Owns a renderer for the given <canvas> element for as long as the view is
 * mounted, and keeps its size in step with the element's and the display's
 * pixel density.
 *
 * The rendering lifecycle deliberately does not depend on layout events:
 * - The renderer is created synchronously on mount (the canvas element is
 *   guaranteed to exist in useLayoutEffect; a zero size at that point is
 *   fine, the view paints once the canvas is measurable).
 * - A ResizeObserver on the canvas itself resizes and repaints
 *   synchronously (its callbacks run after layout, before paint), and is
 *   also the source of the user-facing onLayout event.
 * - The renderer belongs to the layout effect, which React re-runs on a
 *   preserved element under StrictMode's DEV double-invoke and when an
 *   Activity/offscreen subtree is hidden and revealed (#3976). The element
 *   holds nothing a renderer has to take over: a new renderer just sizes it
 *   and paints.
 */
export const useSkiaWebRenderer = (
  canvasRef: RefObject<HTMLCanvasElement | null>,
  host: WebRendererHost
): RefObject<Renderer | null> => {
  const rendererRef = useRef<Renderer | null>(null);
  const hostRef = useRef(host);
  useLayoutEffect(() => {
    hostRef.current = host;
  }, [host]);

  useLayoutEffect(() => {
    const canvas = canvasRef.current;
    if (!canvas) {
      return undefined;
    }
    const renderer: Renderer = new WebGPURenderer(canvas, () =>
      hostRef.current.paint(renderer)
    );
    rendererRef.current = renderer;

    const paint = () => hostRef.current.paint(renderer);

    // The renderer constructor already sized the element from the current
    // layout, so the observer's initial delivery only repaints if the size
    // changed in between.
    let lastWidth = canvas.clientWidth;
    let lastHeight = canvas.clientHeight;
    let lastPixelDensity = window.devicePixelRatio;
    const resizeIfNeeded = () => {
      const width = canvas.clientWidth;
      const height = canvas.clientHeight;
      const pixelDensity = window.devicePixelRatio;
      if (
        width === lastWidth &&
        height === lastHeight &&
        pixelDensity === lastPixelDensity
      ) {
        return;
      }
      lastWidth = width;
      lastHeight = height;
      lastPixelDensity = pixelDensity;
      renderer.onResize();
      paint();
    };

    const observer = new ResizeObserver((entries) => {
      resizeIfNeeded();
      const layoutHandler = hostRef.current.onLayout;
      if (layoutHandler) {
        const { left, top, width, height } = entries[0].contentRect;
        // setTimeout 0 is taken from react-native-web (UIManager)
        setTimeout(
          () => layoutHandler(makeLayoutEvent(left, top, width, height)),
          0
        );
      }
    });
    observer.observe(canvas);

    // A pixel-density change with no CSS size change (browser zoom, moving
    // the window to another display) doesn't trigger the ResizeObserver:
    // watch it via matchMedia, re-arming the query for each new density.
    // This degrades gracefully where unsupported: without matchMedia or
    // MediaQueryList.addEventListener (older Safari), or where the query
    // never matches because the resolution feature is unknown (Safari < 16),
    // density-only changes simply don't repaint, everything else still does.
    let media: MediaQueryList | null = null;
    const onPixelDensityChange = () => {
      resizeIfNeeded();
      watchPixelDensity();
    };
    const watchPixelDensity = () => {
      media?.removeEventListener("change", onPixelDensityChange);
      media = null;
      if (typeof window.matchMedia === "function") {
        const query = window.matchMedia(
          `(resolution: ${window.devicePixelRatio}dppx)`
        );
        if (typeof query.addEventListener === "function") {
          media = query;
          media.addEventListener("change", onPixelDensityChange);
        }
      }
    };
    watchPixelDensity();

    // Paint any content that was dispatched before the renderer existed.
    paint();

    return () => {
      observer.disconnect();
      media?.removeEventListener("change", onPixelDensityChange);
      rendererRef.current = null;
      renderer.dispose();
    };
  }, [canvasRef]);

  return rendererRef;
};

/* global OffscreenCanvas */
import type {
  CanvasKit,
  GrDirectContext,
  WebGLContextHandle,
} from "canvaskit-wasm";

import { SkiaSurfaceUnavailableError } from "../types/Errors";

import { JsiSkSurface } from "./JsiSkSurface";

// One WebGL context per CanvasKit instance, shared by every <Canvas> on the
// page (SkiaWebRenderer) and every offscreen surface (JsiSkSurfaceFactory).
//
// Browsers cap the number of live WebGL contexts per page (16 in Chrome,
// which then evicts the oldest one, visible or not), and a context per
// <canvas> element and per offscreen surface used to run into that cap. The
// shared context lives on a canvas of its own that is never shown: a view
// draws its frame on that canvas's drawing buffer and copies it onto its own
// element (present()), an offscreen surface is a texture. Sharing also lets
// the snapshot of any surface be drawn on any other, which a texture from
// another context can't be.
//
// The drawing buffer only ever grows, to the largest view so far, and a view
// draws in its bottom-left corner: resizing the buffer reallocates it, which
// costs about 0.7 ms. Copying a corner out of it takes the JS thread about
// 0.01 ms where the 2D canvas is GPU accelerated; the rest of the cost is in
// the browser's GPU process. Where it is not accelerated, the copy can wait
// for the GPU: 0.5 ms each with ten views (measured on Chrome, Apple M5 Max).
//
// What is left to lose the context is a GPU reset (or WEBGL_lose_context, in
// tests). The browser restores it once it can, provided the loss was
// acknowledged (preventDefault on webglcontextlost). Everything built on the
// context is gone by then and gets rebuilt: the views repaint through
// onRestored(), and an offscreen surface the app kept reports itself dead
// (see JsiSkSurface).

export type SharedCanvas = OffscreenCanvas | HTMLCanvasElement;
type GL = WebGLRenderingContext | WebGL2RenderingContext;

/**
 * Tells whether the context a surface was built on is still the live one.
 */
export interface ContextLease {
  isAlive(): boolean;
}

// Unregisters a context from CanvasKit's registry, which otherwise retains
// the canvas (and, for an element, its detached DOM tree) forever (#3924).
export const deleteContextHandle = (
  CanvasKit: CanvasKit,
  handle: WebGLContextHandle
) => {
  CanvasKit.deleteContext(handle);
  // Making the now-deleted handle current clears CanvasKit's current-context
  // globals (GLctx/Module.ctx), which would otherwise keep referencing the
  // context until another one becomes current. With a deleted handle this is
  // a no-op that returns null without creating anything.
  CanvasKit.MakeWebGLContext(handle);
};

// The WebGL context getters of the two canvas kinds are the same.
const getGL = (canvas: SharedCanvas): GL | null => {
  const element = canvas as HTMLCanvasElement;
  return element.getContext("webgl2") ?? element.getContext("webgl");
};

// Surfaces on the drawing buffer are kept per size: a page that animates views
// of different sizes reuses them every frame. Building one blocks the JS thread
// for about 0.45 ms, and views that draw in turn miss on every draw once there
// are more sizes than this, so it is well above what a page animates at once.
// The surfaces wrap the drawing buffer: they own no pixels.
const MAX_SCREENS = 64;

export class SharedWebGLContext {
  readonly gl: GL;
  private handle: WebGLContextHandle = 0;
  private grContext: GrDirectContext | null = null;
  // Counts the GrDirectContexts built so far: a surface built on an earlier
  // one is dead.
  private generation = 0;
  // The surfaces wrapping the drawing buffer, by "width x height", least
  // recently used first.
  private readonly screens = new Map<string, JsiSkSurface>();
  private readonly restoreListeners = new Set<() => void>();
  // A failing surface fails on every frame: say so once.
  private warnedAboutSurface = false;

  constructor(
    private readonly CanvasKit: CanvasKit,
    readonly canvas: SharedCanvas
  ) {
    const handle = this.createHandle();
    // CanvasKit just created the context (with the attributes it wants);
    // asking for it again hands back the same object.
    const gl = getGL(canvas);
    if (!gl) {
      deleteContextHandle(CanvasKit, handle);
      throw new SkiaSurfaceUnavailableError(
        "Could not create a WebGL context",
        "webgl"
      );
    }
    this.gl = gl;
    this.build(handle);
    const target = canvas as EventTarget;
    target.addEventListener("webglcontextlost", (event) => {
      // Browsers only restore a lost context if the page asked for it by
      // cancelling the event.
      event.preventDefault();
      this.release();
    });
    target.addEventListener("webglcontextrestored", () => {
      this.build(this.createHandle());
      this.restoreListeners.forEach((listener) => listener());
    });
  }

  // Registers the canvas's context with CanvasKit, creating the context the
  // first time. Emscripten enables the extensions and caches their objects
  // per registration, and a context loss invalidates both: a restored
  // context is registered anew.
  private createHandle() {
    const handle = this.CanvasKit.GetWebGLContext(this.canvas);
    if (!handle) {
      throw new SkiaSurfaceUnavailableError(
        "Could not create a WebGL context",
        "webgl"
      );
    }
    return handle;
  }

  private build(handle: WebGLContextHandle) {
    let grContext: GrDirectContext | null = null;
    try {
      grContext = this.CanvasKit.MakeWebGLContext(handle);
    } finally {
      if (!grContext) {
        // Whether it returned null or threw, don't leave the registry
        // holding on to the canvas.
        deleteContextHandle(this.CanvasKit, handle);
      }
    }
    if (!grContext) {
      throw new SkiaSurfaceUnavailableError(
        "Could not create a graphics context",
        "graphics"
      );
    }
    this.handle = handle;
    this.grContext = grContext;
    this.generation++;
    // The web renders in sRGB, like Android: surfaces are tagged sRGB, so the
    // buffer has to be too. Tagged Display P3, the browser would read their
    // sRGB values as P3 and show every color more saturated (#4482).
    this.gl.drawingBufferColorSpace = "srgb";
  }

  // Frees everything built on the context. The GL objects are already gone
  // when the browser took the context away; what is released here is what
  // CanvasKit and Skia hold.
  private release() {
    if (this.grContext) {
      this.grContext.releaseResourcesAndAbandonContext();
    }
    this.deleteScreens();
    if (this.grContext) {
      this.grContext.delete();
      this.grContext = null;
    }
    if (this.handle) {
      deleteContextHandle(this.CanvasKit, this.handle);
      this.handle = 0;
    }
  }

  /**
   * The graphics context to build surfaces on, or null while the WebGL
   * context is lost (the browser restores it, see onRestored()).
   */
  getGrContext(): GrDirectContext | null {
    // Between the loss and its event, the context is gone but not released
    // yet: nothing can be built on it either way.
    if (!this.grContext || this.gl.isContextLost()) {
      return null;
    }
    return this.grContext;
  }

  private deleteScreens() {
    this.screens.forEach((screen) => screen.ref.delete());
    this.screens.clear();
  }

  /**
   * A surface of the given size on the canvas's drawing buffer, in its
   * bottom-left corner. The buffer holds one frame at a time: draw, flush,
   * then present() it before the next draw.
   *
   * Null when there is nothing to draw on: the context is lost, or it can't
   * make a surface of that size (larger than the GPU allows, say).
   */
  acquireScreen(width: number, height: number): JsiSkSurface | null {
    const grContext = this.getGrContext();
    if (!grContext) {
      return null;
    }
    const { canvas, screens } = this;
    if (canvas.width < width || canvas.height < height) {
      // Sizing the canvas reallocates the buffer: the surfaces on it are
      // rebuilt.
      this.deleteScreens();
      canvas.width = Math.max(canvas.width, width);
      canvas.height = Math.max(canvas.height, height);
    }
    const key = `${width}x${height}`;
    const known = screens.get(key);
    if (known) {
      // Back to the end of the map: the sizes in use outlive the ones a resize
      // went through.
      screens.delete(key);
      screens.set(key, known);
      return known;
    }
    const surface = this.CanvasKit.MakeOnScreenGLSurface(
      grContext,
      width,
      height,
      this.CanvasKit.ColorSpace.SRGB
    );
    if (!surface) {
      // Not thrown: a view draws from a microtask or a ResizeObserver
      // callback, where an error reaches neither the app's code nor a React
      // error boundary. The view keeps its frame, like it does while the
      // context is lost, and tries again on its next draw.
      if (!this.warnedAboutSurface) {
        this.warnedAboutSurface = true;
        console.warn(
          `[react-native-skia] Could not create a ${width}x${height} surface on the WebGL context: the canvas stays blank.`
        );
      }
      return null;
    }
    if (screens.size === MAX_SCREENS) {
      const leastRecent = screens.keys().next().value!;
      screens.get(leastRecent)!.ref.delete();
      screens.delete(leastRecent);
    }
    const screen = new JsiSkSurface(this.CanvasKit, surface);
    screens.set(key, screen);
    return screen;
  }

  /**
   * Copies the frame just drawn on a surface of that size onto a view's
   * element.
   */
  present(ctx: CanvasRenderingContext2D, width: number, height: number) {
    const { canvas } = this;
    ctx.drawImage(
      canvas,
      0,
      canvas.height - height,
      width,
      height,
      0,
      0,
      width,
      height
    );
  }

  /**
   * A lease on the current context, for a surface built on it now.
   */
  lease(): ContextLease {
    const { generation } = this;
    return {
      isAlive: () =>
        generation === this.generation && this.getGrContext() !== null,
    };
  }

  /**
   * Calls the listener each time the context was lost and is back, with
   * everything built on the old one gone. Returns the unsubscribe function.
   */
  onRestored(listener: () => void) {
    this.restoreListeners.add(listener);
    return () => {
      this.restoreListeners.delete(listener);
    };
  }
}

// A render target is a texture of its own and a view's frame is handed over
// right after it is drawn: the canvas only has to exist, its size is set by
// whatever is being drawn.
const makeSharedWebGLContext = (CanvasKit: CanvasKit) => {
  if (typeof OffscreenCanvas !== "undefined") {
    try {
      return new SharedWebGLContext(CanvasKit, new OffscreenCanvas(1, 1));
    } catch (error) {
      // Safari has no WebGL on OffscreenCanvas before macOS 14 and iOS 17,
      // but it has it on a canvas element.
      if (
        typeof document === "undefined" ||
        !(error instanceof SkiaSurfaceUnavailableError) ||
        error.context !== "webgl"
      ) {
        throw error;
      }
    }
  }
  if (typeof document !== "undefined") {
    return new SharedWebGLContext(CanvasKit, document.createElement("canvas"));
  }
  return null;
};

const contexts = new WeakMap<CanvasKit, SharedWebGLContext>();

/**
 * The context shared by the page, created on first use. Null where no canvas
 * can be made (Node), throws where WebGL is unavailable.
 */
export const getSharedWebGLContext = (CanvasKit: CanvasKit) => {
  const known = contexts.get(CanvasKit);
  if (known) {
    return known;
  }
  const shared = makeSharedWebGLContext(CanvasKit);
  if (shared) {
    contexts.set(CanvasKit, shared);
  }
  return shared;
};

/**
 * The shared context if the page has made one already (test hook).
 */
export const peekSharedWebGLContext = (CanvasKit: CanvasKit) =>
  contexts.get(CanvasKit) ?? null;

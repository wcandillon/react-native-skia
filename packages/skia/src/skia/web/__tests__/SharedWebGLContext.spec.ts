/**
 * @jest-environment jsdom
 */
import type { CanvasKit } from "canvaskit-wasm";

import type { SkSurface } from "../../types";
import {
  installWebEnvironment,
  resetWebEnvironment,
  installCanvasKit,
  offscreenCanvases,
  sharedContext,
  webglContexts,
  flushMicrotasks,
  MockOffscreenCanvas,
} from "../../../views/__tests__/web-setup";
import { JsiSkSurfaceFactory } from "../JsiSkSurfaceFactory";
import { getSharedWebGLContext } from "../SharedWebGLContext";
import { SkiaSurfaceUnavailableError, isSkiaError } from "../../types/Errors";

// Offscreen surfaces on the shared WebGL context: one context for all of
// them (a context per surface, never released, used to run into the
// browser's per-page limit), and what happens to them when the browser takes
// the context away.

beforeAll(installWebEnvironment);

beforeEach(resetWebEnvironment);

const factory = () => {
  const mock = installCanvasKit();
  return {
    ...mock,
    Surface: new JsiSkSurfaceFactory(
      mock.CanvasKitMock as unknown as CanvasKit
    ),
  };
};

describe("SharedWebGLContext", () => {
  it("builds every offscreen surface on one context, which outlives them", () => {
    const { Surface, CanvasKitMock, registry } = factory();
    const surfaces: SkSurface[] = [];
    for (let i = 0; i < 20; i++) {
      const surface = Surface.MakeOffscreen(256, 256)!;
      surface.getCanvas().drawColor(Float32Array.of(1, 0, 0, 1));
      surface.flush();
      surfaces.push(surface);
    }
    expect(CanvasKitMock.GetWebGLContext).toHaveBeenCalledTimes(1);
    expect(CanvasKitMock.MakeRenderTarget).toHaveBeenCalledTimes(20);
    expect(offscreenCanvases).toHaveLength(1);
    surfaces.forEach((surface) => surface.dispose());
    expect(CanvasKitMock.deleteContext).not.toHaveBeenCalled();
    expect(registry.size).toBe(1);
    expect(sharedContext().lost).toBe(false);
  });

  it("uses the same context as the views", () => {
    const { Surface, CanvasKitMock } = factory();
    const shared = getSharedWebGLContext(
      CanvasKitMock as unknown as CanvasKit
    )!;
    const grContext = shared.getGrContext();
    Surface.MakeOffscreen(8, 8);
    expect(CanvasKitMock.MakeRenderTarget).toHaveBeenCalledWith(
      grContext,
      8,
      8
    );
    expect(CanvasKitMock.GetWebGLContext).toHaveBeenCalledTimes(1);
  });

  it("reports a surface dead once the context was lost, and builds new ones after the restore", async () => {
    const { Surface, CanvasKitMock, grContext, registry } = factory();
    const kept = Surface.MakeOffscreen(64, 64)!;
    kept.flush();

    const ctx = sharedContext();
    ctx.lose();
    // Gone already, even before the loss is announced.
    expect(() => kept.getCanvas()).toThrow(/context .* was lost/);
    // A surface is made all the same, on the CPU, like the objects of a
    // lost GPU device on native.
    expect(Surface.MakeOffscreen(64, 64)).toBeTruthy();
    expect(CanvasKitMock.MakeSurface).toHaveBeenCalledWith(64, 64);
    await flushMicrotasks();
    expect(ctx.restoreAllowed).toBe(true);
    expect(grContext.releaseResourcesAndAbandonContext).toHaveBeenCalledTimes(
      1
    );
    expect(registry.size).toBe(0);
    expect(() => kept.flush()).toThrow(/context .* was lost/);
    expect(() => kept.makeImageSnapshot()).toThrow(/context .* was lost/);
    // Sizes don't need the context.
    expect(() => kept.width()).not.toThrow();

    ctx.restore();
    await flushMicrotasks();
    expect(CanvasKitMock.GetWebGLContext).toHaveBeenCalledTimes(2);
    expect(registry.size).toBe(1);
    const fresh = Surface.MakeOffscreen(64, 64)!;
    expect(() => fresh.getCanvas()).not.toThrow();
    // The kept surface was built on the previous context.
    expect(() => kept.getCanvas()).toThrow(/context .* was lost/);
    // Disposing it is still fine.
    expect(() => kept.dispose()).not.toThrow();
  });

  it("lives on a detached canvas element where OffscreenCanvas is unavailable", () => {
    const { Surface, CanvasKitMock } = factory();
    // eslint-disable-next-line @typescript-eslint/no-explicit-any
    const OffscreenCanvasMock = (global as any).OffscreenCanvas;
    // eslint-disable-next-line @typescript-eslint/no-explicit-any
    delete (global as any).OffscreenCanvas;
    try {
      const surface = Surface.MakeOffscreen(32, 32)!;
      expect(CanvasKitMock.MakeRenderTarget).toHaveBeenCalledTimes(1);
      const canvas = CanvasKitMock.GetWebGLContext.mock
        .calls[0][0] as unknown as HTMLCanvasElement;
      expect(canvas).toBeInstanceOf(HTMLCanvasElement);
      expect(canvas.isConnected).toBe(false);
      expect(webglContexts.has(canvas)).toBe(true);
      expect(offscreenCanvases).toHaveLength(0);
      surface.dispose();
    } finally {
      // eslint-disable-next-line @typescript-eslint/no-explicit-any
      (global as any).OffscreenCanvas = OffscreenCanvasMock;
    }
  });

  it("lives on a detached canvas element where OffscreenCanvas has no WebGL", () => {
    const { Surface, CanvasKitMock, registry } = factory();
    const getContext = jest
      .spyOn(MockOffscreenCanvas.prototype, "getContext")
      .mockReturnValue(null);
    try {
      expect(Surface.MakeOffscreen(32, 32)).not.toBeNull();
      expect(Surface.MakeOffscreen(32, 32)).not.toBeNull();
      // One try on each kind of canvas, then the context is kept.
      expect(CanvasKitMock.GetWebGLContext).toHaveBeenCalledTimes(2);
      expect(registry.size).toBe(1);
      const [canvas] = registry.values();
      expect(canvas).toBeInstanceOf(HTMLCanvasElement);
      expect((canvas as HTMLCanvasElement).isConnected).toBe(false);
    } finally {
      getContext.mockRestore();
    }
  });

  it("leaves no context registered when the graphics context cannot be built", () => {
    const { Surface, CanvasKitMock, registry } = factory();
    CanvasKitMock.MakeWebGLContext.mockImplementationOnce(() => {
      throw new Error("RuntimeError: null function or function signature");
    });
    expect(() => Surface.MakeOffscreen(8, 8)).toThrow();
    expect(registry.size).toBe(0);
    // Trying again gets a context.
    expect(Surface.MakeOffscreen(8, 8)).not.toBeNull();
    expect(registry.size).toBe(1);
  });

  // Apps fall back to an empty state on these: they are recognized by their
  // class and name, whatever their message says.
  const surfaceError = (run: () => unknown) => {
    try {
      run();
    } catch (e) {
      return e;
    }
    throw new Error("expected the call to throw");
  };

  it("throws a SkiaSurfaceUnavailableError without a WebGL context", () => {
    const { Surface, CanvasKitMock, registry } = factory();
    CanvasKitMock.GetWebGLContext.mockImplementation(() => 0);
    const error = surfaceError(() => Surface.MakeOffscreen(8, 8));
    expect(error).toBeInstanceOf(SkiaSurfaceUnavailableError);
    expect((error as SkiaSurfaceUnavailableError).context).toBe("webgl");
    expect(isSkiaError(error, "SkiaSurfaceUnavailableError")).toBe(true);
    expect(registry.size).toBe(0);
  });

  it("throws a SkiaSurfaceUnavailableError without a graphics context", () => {
    const { Surface, CanvasKitMock, registry } = factory();
    CanvasKitMock.MakeWebGLContext.mockImplementationOnce(() => null);
    const error = surfaceError(() => Surface.MakeOffscreen(8, 8));
    expect(error).toBeInstanceOf(SkiaSurfaceUnavailableError);
    expect((error as SkiaSurfaceUnavailableError).context).toBe("graphics");
    expect(registry.size).toBe(0);
  });

  it("does not report other failures as an unavailable surface", () => {
    const { Surface, CanvasKitMock } = factory();
    CanvasKitMock.MakeWebGLContext.mockImplementationOnce(() => {
      throw new Error("Could not create a WebGL context");
    });
    // The same words, from somewhere else: not one of ours.
    const error = surfaceError(() => Surface.MakeOffscreen(8, 8));
    expect(error).not.toBeInstanceOf(SkiaSurfaceUnavailableError);
    expect(isSkiaError(error)).toBe(false);
  });

  it("reuses the surfaces of many sizes drawn in turn", () => {
    const { CanvasKitMock } = factory();
    const shared = getSharedWebGLContext(
      CanvasKitMock as unknown as CanvasKit
    )!;
    // The buffer is at its full size: growing it drops the surfaces.
    shared.acquireScreen(500, 500);
    CanvasKitMock.MakeOnScreenGLSurface.mockClear();
    for (let frame = 0; frame < 3; frame++) {
      for (let i = 0; i < 20; i++) {
        shared.acquireScreen(100 + i, 100 + i);
      }
    }
    expect(CanvasKitMock.MakeOnScreenGLSurface).toHaveBeenCalledTimes(20);
  });

  it("keeps the surface of a size in use while another view is resized", () => {
    const { CanvasKitMock } = factory();
    const shared = getSharedWebGLContext(
      CanvasKitMock as unknown as CanvasKit
    )!;
    shared.acquireScreen(1000, 1000);
    const inUse = shared.acquireScreen(50, 50);
    for (let i = 0; i < 200; i++) {
      shared.acquireScreen(100 + i, 100);
      expect(shared.acquireScreen(50, 50)).toBe(inUse);
    }
    // The sizes the resize went through are not kept forever.
    CanvasKitMock.MakeOnScreenGLSurface.mockClear();
    shared.acquireScreen(100, 100);
    expect(CanvasKitMock.MakeOnScreenGLSurface).toHaveBeenCalledTimes(1);
  });
});

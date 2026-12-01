/**
 * @jest-environment jsdom
 */
/* global HTMLCanvasElement */
import "./web-setup-globals";
// Installs global.SkiaViewApi, which the web container reads on load.
import "../../specs/NativeSkiaModule.web";
import React, { act, Activity, StrictMode } from "react";
import { createRoot } from "react-dom/client";

import type { SkPicture } from "../../skia/types";
import type * as CanvasModule from "../../renderer/Canvas";
import type { ISkiaViewApiWeb } from "../../specs/NativeSkiaModule.web";
import { SkiaSGRoot } from "../../sksg/Reconciler";
import { Fill } from "../../renderer/components";
import { SkiaView } from "../SkiaView.web";
import { WebGPURenderer } from "../SkiaWebRenderer";

import {
  BLUE,
  RED,
  TRANSPARENT,
  canvasSize,
  contextOf,
  deliverResize,
  display,
  flushMicrotasks,
  flushTimers,
  getSkia,
  installWebEnvironment,
  loadSkia,
  makePicture,
  mediaQueryListeners,
  PreferredCanvasFormat,
  readCanvas,
  resetWebEnvironment,
} from "./web-setup";

// The web view, driven the way <Canvas> drives it: through
// SkiaViewApi.setJSIProperty. It draws with
// the real skia-wasm on Dawn, into the texture of its element's WebGPU
// context, which the tests read back. The view must paint without ever
// receiving a layout event (#3829): these tests never fire the
// ResizeObserver unless the test does so explicitly.

// Resolve the Platform module to its web implementation, as a web bundler
// would (the native one imports react-native, which jest cannot parse).
jest.mock("../../Platform", () => require("../../Platform/Platform.web"));
jest.mock("../../specs/SkiaViewNativeComponent", () =>
  require("../../specs/SkiaViewNativeComponent.web")
);

beforeAll(async () => {
  installWebEnvironment();
  await loadSkia();
  // What <Canvas> records with (src/skia/Skia.ts).
  global.SkiaApi = getSkia();
});

beforeEach(() => {
  resetWebEnvironment();
  canvasSize.width = 64;
  canvasSize.height = 48;
});

const api = () => global.SkiaViewApi as ISkiaViewApiWeb;

// Dispatches a property the way the reconciler does. The draw is flushed
// from a microtask, hence the async act.
const setProperty = (nativeID: number, name: string, value: unknown) =>
  act(async () => {
    api().setJSIProperty(nativeID, name, value);
  });

const setPicture = (nativeID: number, picture: SkPicture) =>
  setProperty(nativeID, "picture", picture);

interface MountOptions {
  onLayout?: () => void;
  strict?: boolean;
  destroyContextAfterRender?: boolean;
}

const mountView = (nativeID: string, options: MountOptions = {}) => {
  const container = document.createElement("div");
  document.body.appendChild(container);
  const root = createRoot(container);
  const render = ({
    onLayout,
    strict = false,
    destroyContextAfterRender = false,
  }: MountOptions) => {
    const view = (
      <SkiaView
        nativeID={nativeID}
        onLayout={onLayout}
        // eslint-disable-next-line @typescript-eslint/no-deprecated
        __destroyWebGLContextAfterRender={destroyContextAfterRender}
        style={{ width: 64, height: 48 }}
      />
    );
    act(() => {
      root.render(strict ? <StrictMode>{view}</StrictMode> : view);
    });
  };
  render(options);
  const canvas = () => {
    const element = container.querySelector("canvas");
    if (!element) {
      throw new Error("The view has no canvas element");
    }
    return element;
  };
  return {
    render,
    canvas,
    context: () => contextOf(canvas()),
    pixels: () => readCanvas(canvas()),
    unmount: async () => {
      await act(async () => root.unmount());
      container.remove();
    },
  };
};

describe("SkiaView.web", () => {
  it("counts successful paints and reports the element's buffer in pixels", async () => {
    let now = 100;
    const clock = jest.spyOn(performance, "now").mockImplementation(() => now);
    // Each paint takes 2ms.
    const { draw } = WebGPURenderer.prototype;
    const paint = jest
      .spyOn(WebGPURenderer.prototype, "draw")
      .mockImplementation(function (this: WebGPURenderer, frame) {
        const painted = draw.call(this, frame);
        if (painted) {
          now += 2;
        }
        return painted;
      });
    // Unmeasured until the first resize.
    canvasSize.width = 0;
    canvasSize.height = 0;
    // The first picture can reach the registry before its view does.
    api().setJSIProperty(20, "picture", makePicture("red"), 1.5);
    const view = mountView("20");
    try {
      await flushMicrotasks();
      const waiting = api().getStats(20);
      expect(waiting.surface).toBeNull();
      expect(waiting.frames.presented).toBe(0);
      expect(waiting.frames.timeToFirstFrame).toBeNull();
      expect(waiting.frames.recordingsCompleted).toBe(1);

      now += 10;
      display.pixelDensity = 2;
      canvasSize.width = 100;
      canvasSize.height = 50;
      deliverResize();
      const first = api().getStats(20);
      expect(first).toEqual({
        timestamp: 112,
        frames: {
          presented: 1,
          recordingsCompleted: 1,
          timeToFirstFrame: 12,
          totalRecordingTime: 1.5,
          totalSubmissionTime: 2,
          missedDeadlines: 0,
          deferredPresents: 0,
        },
        surface: {
          pixelWidth: 200,
          pixelHeight: 100,
          format: PreferredCanvasFormat,
          bytesPerBuffer: 80000,
        },
      });

      api().makeImageSnapshot(20)?.dispose();
      expect(api().getStats(20).frames).toEqual(first.frames);
      canvasSize.width = 150;
      deliverResize();
      const resized = api().getStats(20);
      expect(resized.surface?.bytesPerBuffer).toBe(120000);
      expect(resized.frames.presented).toBe(2);
      expect(resized.frames.recordingsCompleted).toBe(1);
      expect(resized.frames.totalSubmissionTime).toBe(4);
      expect(resized.frames.timeToFirstFrame).toBe(12);
      api().setJSIProperty(20, "picture", makePicture("blue"), 2.5);
      await flushMicrotasks();
      expect(api().getStats(20).frames).toMatchObject({
        presented: 3,
        recordingsCompleted: 2,
        totalRecordingTime: 4,
        totalSubmissionTime: 6,
        timeToFirstFrame: 12,
      });
      expect(first.frames.presented).toBe(1);
      expect(api().getStats(21).frames.presented).toBe(0);
    } finally {
      paint.mockRestore();
      clock.mockRestore();
      await view.unmount();
    }
    expect(api().getStats(20).surface).toBeNull();
    expect(api().getStats(20).frames.timeToFirstFrame).toBeNull();
  });

  it("paints a picture without ever receiving a layout event", async () => {
    const view = mountView("1");
    const context = view.context();
    // The element is measured on mount: its context is configured right away,
    // on the device skia-wasm draws with.
    expect(context.configure).toHaveBeenCalledTimes(1);
    expect(context.configure.mock.calls[0][0].device).toBe(
      global.SkiaWasm.device
    );
    expect(view.canvas().width).toBe(64);
    expect(view.canvas().height).toBe(48);
    expect(context.getCurrentTexture).not.toHaveBeenCalled();

    // Note that no ResizeObserver entry has been delivered at this point.
    await setPicture(1, makePicture("red"));
    expect(context.getCurrentTexture).toHaveBeenCalledTimes(1);
    const pixels = await view.pixels();
    expect(pixels.at(0, 0)).toEqual(RED);
    expect(pixels.at(63, 47)).toEqual(RED);

    await view.unmount();
  });

  it("holds a picture dispatched while unmeasured and paints it on first resize", async () => {
    canvasSize.width = 0;
    canvasSize.height = 0;
    const view = mountView("2");
    const context = view.context();
    // No measurable size yet: the renderer exists but has nothing to draw on.
    expect(context.configure).not.toHaveBeenCalled();

    await setPicture(2, makePicture("red"));
    expect(context.getCurrentTexture).not.toHaveBeenCalled();

    // The canvas gets its size: the observer delivery must paint the held
    // picture synchronously.
    canvasSize.width = 64;
    canvasSize.height = 48;
    deliverResize();
    expect(context.configure).toHaveBeenCalledTimes(1);
    expect(context.getCurrentTexture).toHaveBeenCalledTimes(1);
    expect((await view.pixels()).at(10, 10)).toEqual(RED);

    await view.unmount();
  });

  it("paints the updates of a task in one frame, the latest picture winning", async () => {
    const view = mountView("3");
    await act(async () => {
      api().setJSIProperty(3, "picture", makePicture("red"));
      api().setJSIProperty(3, "picture", makePicture("blue"));
      api().requestRedraw(3);
    });
    expect(view.context().getCurrentTexture).toHaveBeenCalledTimes(1);
    expect((await view.pixels()).at(0, 0)).toEqual(BLUE);

    // A redraw paints what the view holds again.
    await act(async () => api().requestRedraw(3));
    expect(view.context().getCurrentTexture).toHaveBeenCalledTimes(2);
    expect((await view.pixels()).at(0, 0)).toEqual(BLUE);

    await view.unmount();
  });

  it("repaints at the new size when the element is resized", async () => {
    const view = mountView("4");
    await setPicture(
      4,
      makePicture("red", { x: 0, y: 0, width: 70, height: 4 })
    );

    canvasSize.width = 80;
    deliverResize();
    const canvas = view.canvas();
    expect(canvas.width).toBe(80);
    const pixels = await view.pixels();
    expect(pixels.width).toBe(80);
    expect(pixels.at(69, 0)).toEqual(RED);
    expect(pixels.at(70, 0)).toEqual(TRANSPARENT);
    // Resizing keeps the configuration of the context.
    expect(view.context().configure).toHaveBeenCalledTimes(1);

    await view.unmount();
  });

  // As a native view holds a reference to its picture: the container
  // disposes its own once the next frame replaces it or the scene unmounts.
  it("keeps showing a picture its sender has disposed", async () => {
    const view = mountView("26");
    const picture = makePicture("red");
    await setPicture(26, picture);
    picture.dispose();

    canvasSize.width = 80;
    deliverResize();
    expect((await view.pixels()).at(79, 0)).toEqual(RED);

    await view.unmount();
  });

  it("repaints at the new density when the pixel density changes", async () => {
    const view = mountView("5");
    await setPicture(
      5,
      makePicture("blue", { x: 0, y: 0, width: 16, height: 16 })
    );
    expect(view.context().getCurrentTexture).toHaveBeenCalledTimes(1);

    // Browser zoom / moving to another display: the density changes while
    // the CSS size stays identical, so only the matchMedia watcher fires.
    display.pixelDensity = 2;
    act(() => {
      mediaQueryListeners.slice().forEach((cb) => cb());
    });
    expect(view.context().getCurrentTexture).toHaveBeenCalledTimes(2);
    expect(view.canvas().width).toBe(128);
    expect(view.canvas().height).toBe(96);
    const pixels = await view.pixels();
    // 16 points are 32 pixels.
    expect(pixels.at(31, 31)).toEqual(BLUE);
    expect(pixels.at(32, 32)).toEqual(TRANSPARENT);

    await view.unmount();
  });

  it("fires onLayout from the resize observer", async () => {
    const onLayout = jest.fn();
    const view = mountView("6", { onLayout });
    deliverResize();
    // onLayout is delivered from a macrotask, like react-native-web.
    expect(onLayout).not.toHaveBeenCalled();
    await flushTimers();
    expect(onLayout).toHaveBeenCalledTimes(1);
    expect(onLayout.mock.calls[0][0].nativeEvent.layout).toEqual({
      x: 0,
      y: 0,
      width: 64,
      height: 48,
    });

    await view.unmount();
  });

  it("measures its element", async () => {
    const view = mountView("7");
    jest.spyOn(view.canvas(), "getBoundingClientRect").mockReturnValue({
      left: 10,
      top: 20,
      width: 64,
      height: 48,
    } as DOMRect);
    const measure = jest.fn();
    const measureInWindow = jest.fn();
    api().views["7"].measure(measure);
    api().views["7"].measureInWindow(measureInWindow);
    expect(measure).toHaveBeenCalledWith(10, 20, 64, 48, 10, 20);
    expect(measureInWindow).toHaveBeenCalledWith(10, 20, 64, 48);
    expect(api().size(7)).toEqual({ width: 64, height: 48 });

    await view.unmount();
    expect(api().size(7)).toEqual({ width: 0, height: 0 });
  });

  // #3976: the renderer is built and disposed in a layout effect, but effect
  // cleanup does not imply the host node is gone. React re-runs layout
  // effects on a *preserved* <canvas> element under StrictMode's DEV
  // double-invoke (doubleInvokeEffectsOnFiber) and when an Activity/offscreen
  // subtree is revealed (reappearLayoutEffects). The element holds nothing a
  // renderer has to take over, so the second construction just paints.
  it("keeps the frame when StrictMode re-runs the layout effect", async () => {
    const view = mountView("8", { strict: true });
    const canvas = view.canvas();
    await setPicture(8, makePicture("red"));
    // The first renderer's deferred cleanup found the second one in charge.
    expect(canvas.width).toBe(64);
    expect(view.context().unconfigure).not.toHaveBeenCalled();
    expect((await view.pixels()).at(0, 0)).toEqual(RED);

    await view.unmount();
    expect(canvas.width).toBe(0);
    expect(contextOf(canvas).unconfigure).toHaveBeenCalledTimes(1);
  });

  // A canvas whose renderer is disposed but which stays in the document
  // (hidden in an Activity) must not keep full-size textures.
  it("frees the element's textures when it unmounts", async () => {
    display.pixelDensity = 2;
    const view = mountView("9");
    const canvas = view.canvas();
    const context = view.context();
    await setPicture(9, makePicture("red"));
    expect(canvas.width).toBe(128);
    expect(canvas.height).toBe(96);

    await view.unmount();
    expect(context.unconfigure).toHaveBeenCalledTimes(1);
    expect(canvas.width).toBe(0);
    expect(canvas.height).toBe(0);
  });

  // React runs the layout effect cleanup of a view when the Activity it is in
  // gets hidden, then sets display: none on the subtree. The view is mounted
  // in a wrapper to tell that default from an app that keeps the hidden
  // subtree displayed, as a backdrop under the screen covering it.
  const mountInActivity = (nativeID: string, keepDisplayed: boolean) => {
    const container = document.createElement("div");
    document.body.appendChild(container);
    const root = createRoot(container);
    // React hides a host element through style.setProperty and reveals it by
    // assigning style.display: an app pins the display by refusing both.
    const pinDisplay = (element: HTMLDivElement | null) => {
      if (!element || !keepDisplayed) {
        return;
      }
      const { style } = element;
      const setStyleProperty = style.setProperty.bind(style);
      Object.defineProperty(style, "setProperty", {
        configurable: true,
        value: (property: string, value: string | null, priority?: string) => {
          if (property !== "display") {
            setStyleProperty(property, value, priority);
          }
        },
      });
      Object.defineProperty(style, "display", {
        configurable: true,
        get: () => "contents",
        set: () => {},
      });
    };
    const render = (mode: "visible" | "hidden") =>
      act(async () => {
        root.render(
          <Activity mode={mode}>
            <div ref={pinDisplay}>
              <SkiaView nativeID={nativeID} style={{ width: 64, height: 48 }} />
            </div>
          </Activity>
        );
      });
    return {
      render,
      canvas: () => container.querySelector("canvas") as HTMLCanvasElement,
      unmount: async () => {
        await act(async () => root.unmount());
        container.remove();
      },
    };
  };

  it("frees the element's textures when the Activity it is in gets hidden", async () => {
    const view = mountInActivity("10", false);
    await view.render("visible");
    const canvas = view.canvas();
    const context = contextOf(canvas);
    await setPicture(10, makePicture("red"));
    expect(canvas.width).toBe(64);

    await view.render("hidden");
    expect(context.unconfigure).toHaveBeenCalledTimes(1);
    expect(canvas.width).toBe(0);
    expect(canvas.height).toBe(0);

    // Revealed, the same element is configured, sized and painted again.
    await view.render("visible");
    expect(view.canvas()).toBe(canvas);
    expect(context.configure).toHaveBeenCalledTimes(2);
    expect(canvas.width).toBe(64);
    expect((await readCanvas(canvas)).at(0, 0)).toEqual(RED);

    await view.unmount();
  });

  it("keeps the frame of a hidden Activity the app still displays", async () => {
    const view = mountInActivity("11", true);
    await view.render("visible");
    const canvas = view.canvas();
    const context = contextOf(canvas);
    await setPicture(11, makePicture("red"));
    expect(canvas.width).toBe(64);

    // The canvas is still on screen: freeing it would clear what it shows.
    await view.render("hidden");
    expect(context.unconfigure).not.toHaveBeenCalled();
    expect(canvas.width).toBe(64);
    expect((await readCanvas(canvas)).at(0, 0)).toEqual(RED);

    const frames = context.getCurrentTexture.mock.calls.length;
    await view.render("visible");
    expect(context.getCurrentTexture).toHaveBeenCalledTimes(frames + 1);
    expect((await readCanvas(canvas)).at(0, 0)).toEqual(RED);

    // Gone for good, the element is freed as before.
    await view.unmount();
    expect(context.unconfigure).toHaveBeenCalledTimes(1);
    expect(canvas.width).toBe(0);
  });

  it("ignores the deprecated destroy-context-after-render prop", async () => {
    const view = mountView("12", { destroyContextAfterRender: true });
    const canvas = view.canvas();
    await setPicture(12, makePicture("red"));
    expect((await view.pixels()).at(0, 0)).toEqual(RED);
    expect(canvas.hasAttribute("__destroyWebGLContextAfterRender")).toBe(false);

    // Toggling it keeps the element.
    view.render({ destroyContextAfterRender: false });
    await flushMicrotasks();
    expect(view.canvas()).toBe(canvas);
    expect(view.context().unconfigure).not.toHaveBeenCalled();

    await view.unmount();
  });

  it("makes snapshots of what it shows", async () => {
    display.pixelDensity = 2;
    const view = mountView("13");
    // Nothing to show yet.
    expect(api().makeImageSnapshot(13)).toBeNull();

    await setPicture(
      13,
      makePicture("blue", { x: 0, y: 0, width: 8, height: 8 })
    );
    const frames = view.context().getCurrentTexture.mock.calls.length;
    const image = api().makeImageSnapshot(13)!;
    expect(image.width()).toBe(128);
    expect(image.height()).toBe(96);
    const part = api().makeImageSnapshot(13, {
      x: 0,
      y: 0,
      width: 8,
      height: 8,
    })!;
    expect(part.width()).toBe(16);
    expect(part.height()).toBe(16);
    // Snapshots are made offscreen.
    expect(view.context().getCurrentTexture).toHaveBeenCalledTimes(frames);
    const Skia = getSkia();
    const surface = Skia.Surface.MakeOffscreen(128, 96)!;
    surface.getCanvas().drawImage(image, 0, 0);
    surface.flush();
    const pixels = (await surface.makeImageSnapshot().readPixels())!;
    const at = (x: number, y: number) =>
      Array.from(pixels.subarray((y * 128 + x) * 4, (y * 128 + x) * 4 + 4));
    expect(at(15, 15)).toEqual(BLUE);
    expect(at(16, 16)).toEqual(TRANSPARENT);
    surface.dispose();
    image.dispose();
    part.dispose();

    await view.unmount();
    expect(() => api().makeImageSnapshot(13)).toThrow("is not registered");
  });
});

// Renders a scene with the reconciler of Skia. Its promise settles once the
// commit is done, which act() only performs at the end of its scope: the
// promise is awaited outside of it.
const renderScene = async (root: SkiaSGRoot, element: React.ReactElement) => {
  let rendered: Promise<unknown> | null = null;
  act(() => {
    rendered = root.render(element);
  });
  await rendered;
  // The view paints from a microtask.
  await flushMicrotasks();
};

describe("SkiaView.web and <Canvas>", () => {
  // The whole path of a <Canvas>: the container records the scene with the
  // JS recorder and hands the view a picture of each frame.
  it("shows the frames a container records", async () => {
    const view = mountView("27");
    const root = new SkiaSGRoot(getSkia(), 27);
    await renderScene(root, <Fill color="red" />);
    expect((await view.pixels()).at(0, 0)).toEqual(RED);

    // A new frame replaces the previous one.
    await renderScene(root, <Fill color="blue" />);
    expect((await view.pixels()).at(0, 0)).toEqual(BLUE);

    // Unmounting the scene leaves the frame on the view.
    let unmounted: Promise<unknown> | null = null;
    act(() => {
      unmounted = root.unmount();
    });
    await unmounted;
    await flushMicrotasks();
    expect((await view.pixels()).at(0, 0)).toEqual(BLUE);

    await view.unmount();
  });

  // A hidden Activity unregisters the view and unmounts the scene; revealed,
  // <Canvas> records its scene again in a layout effect, which runs after the
  // view's own. The view must be registered by then, or the recording is
  // dropped as one for a view that is gone. This runs on React's scheduler,
  // not act(): the order of the passive effects of the page and the commit
  // of the scene is the browser's.
  it("shows the scene a <Canvas> records when its Activity is revealed", async () => {
    // Loaded once global.SkiaApi is set: src/skia/Skia.ts reads it on load.
    const { Canvas } = require("../../renderer/Canvas") as typeof CanvasModule;
    // eslint-disable-next-line @typescript-eslint/no-explicit-any
    const env = global as any;
    env.IS_REACT_ACT_ENVIRONMENT = false;
    const settle = () => new Promise((resolve) => setTimeout(resolve, 50));
    const container = document.createElement("div");
    document.body.appendChild(container);
    const root = createRoot(container);
    const render = async (mode: "visible" | "hidden", color: string) => {
      root.render(
        <Activity mode={mode}>
          <Canvas style={{ width: 64, height: 48 }}>
            <Fill color={color} />
          </Canvas>
        </Activity>
      );
      await settle();
    };
    try {
      await render("visible", "red");
      const canvas = container.querySelector("canvas")!;
      expect((await readCanvas(canvas)).at(0, 0)).toEqual(RED);

      // The scene changes while hidden: it is recorded once revealed.
      await render("hidden", "blue");
      expect(contextOf(canvas).unconfigure).toHaveBeenCalledTimes(1);
      await render("visible", "blue");
      expect(container.querySelector("canvas")).toBe(canvas);
      expect((await readCanvas(canvas)).at(0, 0)).toEqual(BLUE);

      root.unmount();
      await settle();
    } finally {
      env.IS_REACT_ACT_ENVIRONMENT = true;
      container.remove();
    }
  });
});

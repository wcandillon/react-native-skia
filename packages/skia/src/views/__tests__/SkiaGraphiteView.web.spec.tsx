/**
 * @jest-environment jsdom
 */
import "./web-setup-globals";
// Installs global.SkiaViewApi
import "../../specs/NativeSkiaModule.web";
import React, { act } from "react";
import { createRoot } from "react-dom/client";

import type {
  SkGraphiteContext,
  SkGraphiteRecording,
  SkPicture,
} from "../../skia/types";
import type { ISkiaViewApiWeb } from "../../specs/NativeSkiaModule.web";
import { SkiaGraphiteView } from "../SkiaGraphiteView";
import type { SkiaGraphiteViewRef } from "../SkiaGraphiteView";

import {
  BLUE,
  RED,
  TRANSPARENT,
  canvasSize,
  contextOf,
  deliverResize,
  display,
  flushMicrotasks,
  getSkia,
  installWebEnvironment,
  loadSkia,
  mediaQueryListeners,
  readCanvas,
  resetWebEnvironment,
} from "./web-setup";

// Resolve the Platform module and the native component to their web
// implementations, as a web bundler would (the native ones import
// react-native, which jest cannot parse).
jest.mock("../../Platform", () => require("../../Platform/Platform.web"));
jest.mock("../../specs/SkiaViewNativeComponent", () =>
  require("../../specs/SkiaViewNativeComponent.web")
);

beforeAll(async () => {
  installWebEnvironment();
  await loadSkia();
});

beforeEach(() => {
  resetWebEnvironment();
  canvasSize.width = 64;
  canvasSize.height = 48;
});

const mountView = () => {
  const container = document.createElement("div");
  document.body.appendChild(container);
  const root = createRoot(container);
  const ref = React.createRef<SkiaGraphiteViewRef>();
  act(() => {
    root.render(
      <SkiaGraphiteView ref={ref} style={{ width: 64, height: 48 }} />
    );
  });
  const canvas = () => container.querySelector("canvas")!;
  return {
    ref,
    canvas,
    context: () => contextOf(canvas()),
    pixels: () => readCanvas(canvas()),
    unmount: async () => {
      await act(async () => root.unmount());
      container.remove();
    },
  };
};

// The picture a recording of the web view holds.
const pictureOf = (recording: SkGraphiteRecording) =>
  (recording as unknown as { picture: SkPicture }).picture;

// Records a frame that fills `width` points from the left with `color`.
const record = (ctx: SkGraphiteContext, color: string, width = 1000) => {
  const Skia = getSkia();
  const canvas = ctx.beginRecording();
  const paint = Skia.Paint();
  paint.setColor(Skia.Color(color));
  canvas.drawRect({ x: 0, y: 0, width, height: 1000 }, paint);
  paint.dispose();
  return ctx.finishRecording();
};

const submitFrame = (ctx: SkGraphiteContext, color: string, width?: number) => {
  const recording = record(ctx, color, width);
  ctx.submit(recording);
  return recording;
};

describe("SkiaGraphiteView on the web", () => {
  it("presents a submitted recording before the next frame", async () => {
    const view = mountView();
    const ctx = view.ref.current!.getContext();
    expect(ctx.width).toBe(64);
    expect(ctx.height).toBe(48);

    submitFrame(ctx, "red");
    // Nothing is painted synchronously: frames are flushed from a microtask.
    expect(view.context().getCurrentTexture).not.toHaveBeenCalled();
    await flushMicrotasks();
    expect(view.context().getCurrentTexture).toHaveBeenCalledTimes(1);
    expect((await view.pixels()).at(63, 47)).toEqual(RED);

    await view.unmount();
  });

  it("presents queued recordings in submission order in one frame", async () => {
    const view = mountView();
    const ctx = view.ref.current!.getContext();
    submitFrame(ctx, "red");
    submitFrame(ctx, "blue", 16);
    await flushMicrotasks();
    expect(view.context().getCurrentTexture).toHaveBeenCalledTimes(1);
    const pixels = await view.pixels();
    expect(pixels.at(15, 0)).toEqual(BLUE);
    expect(pixels.at(16, 0)).toEqual(RED);

    // The next frame starts from a cleared surface.
    submitFrame(ctx, "blue", 16);
    await flushMicrotasks();
    expect((await view.pixels()).at(16, 0)).toEqual(TRANSPARENT);

    await view.unmount();
  });

  it("counts submitted recordings as pending until they are drawn", async () => {
    const view = mountView();
    const ctx = view.ref.current!.getContext();
    expect(ctx.pendingFrames).toBe(0);
    submitFrame(ctx, "red");
    submitFrame(ctx, "blue");
    expect(ctx.pendingFrames).toBe(2);
    await flushMicrotasks();
    expect(ctx.pendingFrames).toBe(0);

    await view.unmount();
  });

  it("keeps a recording submitted while unmeasured and presents it on first resize", async () => {
    canvasSize.width = 0;
    canvasSize.height = 0;
    const view = mountView();
    const ctx = view.ref.current!.getContext();
    expect(() => ctx.beginRecording()).toThrow("no size yet");

    // Measured now, but the renderer has not been told yet.
    canvasSize.width = 64;
    canvasSize.height = 48;
    submitFrame(ctx, "red");
    await flushMicrotasks();
    expect(view.context().configure).not.toHaveBeenCalled();
    expect(ctx.pendingFrames).toBe(1);

    deliverResize();
    expect(view.context().getCurrentTexture).toHaveBeenCalledTimes(1);
    expect(ctx.pendingFrames).toBe(0);
    expect((await view.pixels()).at(0, 0)).toEqual(RED);

    await view.unmount();
  });

  it("replays the frame on screen when the pixel density changes", async () => {
    const view = mountView();
    submitFrame(view.ref.current!.getContext(), "blue", 16);
    await flushMicrotasks();
    expect(view.context().getCurrentTexture).toHaveBeenCalledTimes(1);

    display.pixelDensity = 2;
    act(() => {
      mediaQueryListeners.slice().forEach((cb) => cb());
    });
    expect(view.context().getCurrentTexture).toHaveBeenCalledTimes(2);
    const pixels = await view.pixels();
    expect(pixels.width).toBe(128);
    expect(pixels.at(31, 0)).toEqual(BLUE);
    expect(pixels.at(32, 0)).toEqual(TRANSPARENT);

    await view.unmount();
  });

  it("allows one open recording at a time", async () => {
    const view = mountView();
    const ctx = view.ref.current!.getContext();
    expect(() => ctx.finishRecording()).toThrow("no recording is open");
    ctx.beginRecording();
    expect(() => ctx.beginRecording()).toThrow("already open");
    ctx.finishRecording().dispose();
    expect(() => ctx.beginRecording()).not.toThrow();
    ctx.finishRecording().dispose();
    expect(() => ctx.submit({} as SkGraphiteRecording)).toThrow(
      "expects a recording from finishRecording()"
    );

    await view.unmount();
  });

  // A recording is the client's to dispose, but the view holds its picture
  // while it is queued or on screen.
  it("deletes a disposed recording's picture once the view lets go of it", async () => {
    const view = mountView();
    const ctx = view.ref.current!.getContext();
    const first = submitFrame(ctx, "red");
    const disposeFirst = jest.spyOn(pictureOf(first), "dispose");
    // Disposed while queued: still presented.
    first.dispose();
    expect(disposeFirst).not.toHaveBeenCalled();
    await flushMicrotasks();
    expect((await view.pixels()).at(0, 0)).toEqual(RED);
    // On screen, it is replayed on a resize.
    canvasSize.width = 80;
    deliverResize();
    expect((await view.pixels()).at(79, 0)).toEqual(RED);
    expect(disposeFirst).not.toHaveBeenCalled();

    // Replaced on screen, it goes.
    const second = submitFrame(ctx, "blue");
    const disposeSecond = jest.spyOn(pictureOf(second), "dispose");
    await flushMicrotasks();
    expect(disposeFirst).toHaveBeenCalledTimes(1);
    // A recording that was never disposed stays the client's.
    await view.unmount();
    expect(disposeSecond).not.toHaveBeenCalled();
    second.dispose();
    expect(disposeSecond).toHaveBeenCalledTimes(1);
  });

  it("is reachable through SkiaViewApi by native id", async () => {
    const view = mountView();
    const id = view.ref.current!.getNativeId();
    const api = global.SkiaViewApi as ISkiaViewApiWeb;
    const ctx = api.makeGraphiteContext(id, 0, 0, false, false);
    expect(ctx.width).toBe(64);
    expect(api.size(id)).toEqual({ width: 64, height: 48 });

    // Snapshots draw the frame on screen.
    expect(api.makeImageSnapshot(id)).toBeNull();
    submitFrame(ctx, "red");
    // Before it is presented too.
    const queued = api.makeImageSnapshot(id)!;
    expect(queued.width()).toBe(64);
    await flushMicrotasks();
    const image = api.makeImageSnapshot(id)!;
    expect(image.width()).toBe(64);
    expect(image.height()).toBe(48);
    queued.dispose();
    image.dispose();

    await view.unmount();
    expect(() => api.makeGraphiteContext(id, 0, 0, false, false)).toThrow(
      "is mounted"
    );
  });
});

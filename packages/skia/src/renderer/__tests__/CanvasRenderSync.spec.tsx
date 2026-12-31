/**
 * @jest-environment jsdom
 */
import React, { act, useLayoutEffect } from "react";
import { flushSync } from "react-dom";
import { createRoot } from "react-dom/client";

import type { Canvas as CanvasComponent } from "../Canvas";

global.SkiaViewApi = {
  allocateNativeId: () => 1000,
} as unknown as typeof global.SkiaViewApi;

jest.doMock("../../specs/SkiaPictureViewNativeComponent", () => ({
  __esModule: true,
  default: () => null,
}));

jest.doMock("../../external", () => ({ HAS_REANIMATED_3: false }));

jest.doMock("../../skia", () => ({ Skia: {} }));

const Platform = { OS: "ios" };
jest.doMock("../../Platform", () => ({ Platform }));

// The reconciler is the real one, its container records nothing.
jest.doMock("../../sksg/Container", () => ({
  createContainer: () => ({
    root: [],
    mount: () => {},
    unmount: () => {},
    redraw: () => {},
  }),
}));

const { Canvas } = require("../Canvas") as { Canvas: typeof CanvasComponent };

const commits: string[] = [];

const Commit = ({ name }: { name: string }) => {
  useLayoutEffect(() => {
    commits.push(name);
  }, [name]);
  return null;
};

// What is committed once React DOM is done, and once every renderer is.
const mountCanvas = (renderSync?: boolean) => {
  commits.length = 0;
  const root = createRoot(document.createElement("div"));
  let withTheViews: string[] = [];
  act(() => {
    flushSync(() =>
      root.render(
        <>
          <Canvas renderSync={renderSync}>
            <Commit name="canvas" />
          </Canvas>
          <Commit name="views" />
        </>
      )
    );
    withTheViews = [...commits];
  });
  const inTheEnd = [...commits];
  act(() => root.unmount());
  return { withTheViews, inTheEnd };
};

beforeAll(() => {
  Object.assign(globalThis, { IS_REACT_ACT_ENVIRONMENT: true });
});

describe("Canvas renderSync", () => {
  it("commits the children with the views around the canvas", () => {
    expect(mountCanvas(true)).toEqual({
      withTheViews: ["canvas", "views"],
      inTheEnd: ["canvas", "views"],
    });
  });

  it("commits them after these views by default", () => {
    expect(mountCanvas()).toEqual({
      withTheViews: ["views"],
      inTheEnd: ["views", "canvas"],
    });
  });

  it("is ignored on web", () => {
    const platform = jest.replaceProperty(Platform, "OS", "web");
    const onWeb = mountCanvas(true);
    platform.restore();
    expect(onWeb).toEqual({
      withTheViews: ["views"],
      inTheEnd: ["views", "canvas"],
    });
  });
});

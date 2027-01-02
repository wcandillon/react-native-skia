/**
 * @jest-environment jsdom
 */
import React, { act, useLayoutEffect } from "react";
import { flushSync } from "react-dom";
import { createRoot } from "react-dom/client";

import { Canvas } from "../Canvas";
import { Platform } from "../../Platform";

jest.mock("../../specs/SkiaViewNativeComponent", () => ({
  __esModule: true,
  default: () => null,
}));

jest.mock("../../views/api", () => ({
  SkiaViewApi: { allocateNativeID: () => 1000, setJSIProperty: () => {} },
}));

jest.mock("../../skia", () => ({ Skia: {} }));

jest.mock("../../Platform", () => ({ Platform: { OS: "ios" } }));

// The reconciler is the real one, its container records nothing.
jest.mock("../../sksg/Container", () => ({
  createContainer: () => ({
    root: [],
    recordCount: 0,
    mount: () => {},
    unmount: () => {},
    recordAfterCommit: () => {},
  }),
}));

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

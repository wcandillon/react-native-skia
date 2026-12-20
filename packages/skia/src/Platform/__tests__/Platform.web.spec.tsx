/**
 * @jest-environment jsdom
 */
import React, { act } from "react";
import { createRoot } from "react-dom/client";
import type { ViewProps } from "react-native";

import { Platform } from "../Platform.web";

const renderView = (style: ViewProps["style"]) => {
  const container = document.createElement("div");
  const root = createRoot(container);
  act(() => root.render(<Platform.View style={style} />));
  const { width, height, position } = (container.firstChild as HTMLElement)
    .style;
  act(() => root.unmount());
  return { width, height, position };
};

describe("Platform.View on the web", () => {
  beforeAll(() => {
    Object.assign(globalThis, { IS_REACT_ACT_ENVIRONMENT: true });
  });

  it("applies a style object over the default style", () => {
    expect(renderView({ width: 100, position: "absolute" })).toEqual({
      width: "100px",
      height: "",
      position: "absolute",
    });
    expect(renderView(undefined).position).toBe("relative");
  });

  it("flattens an array of styles", () => {
    expect(
      renderView([
        { width: 100, height: 100 },
        false,
        [{ height: 200 }, null, undefined],
      ])
    ).toEqual({ width: "100px", height: "200px", position: "relative" });
  });
});

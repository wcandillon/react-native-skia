/**
 * @jest-environment jsdom
 */
import React, { act } from "react";
import { createRoot } from "react-dom/client";

import type { SkSVG } from "../../types";
import { useSVG } from "../SVG.web";

jest.mock("../../Skia", () => ({
  // Like Skia, a new object for every call.
  Skia: { SVG: { MakeFromString: (svg: string) => ({ svg }) } },
}));

jest.mock("../../../Platform", () => ({ Platform: { OS: "web" } }));

const mockFetch = jest.fn((uri: string) => {
  if (mockFetch.mock.calls.length > 5) {
    // Ends a loop, for the test to fail rather than hang.
    return new Promise<{ text: () => Promise<string> }>(() => {});
  }
  return uri.startsWith("missing")
    ? Promise.reject(new Error(uri))
    : Promise.resolve({ text: () => Promise.resolve(`<svg id="${uri}" />`) });
});

// Lets a few loads go through, should there be more than one.
const settle = async () => {
  for (let i = 0; i < 5; i++) {
    await act(async () => {
      await new Promise((resolve) => setTimeout(resolve, 0));
    });
  }
};

const mount = (onError: (err: Error) => void) => {
  const result: { svg: SkSVG | null } = { svg: null };
  const Probe = ({ source }: { source: string | null }) => {
    result.svg = useSVG(source, (err) => onError(err));
    return null;
  };
  const root = createRoot(document.createElement("div"));
  return {
    result,
    render: async (source: string | null) => {
      act(() => root.render(<Probe source={source} />));
      await settle();
    },
    unmount: () => act(() => root.unmount()),
  };
};

describe("useSVG on the web", () => {
  beforeAll(() => {
    Object.assign(globalThis, {
      IS_REACT_ACT_ENVIRONMENT: true,
      fetch: mockFetch,
    });
  });

  beforeEach(() => {
    mockFetch.mockClear();
  });

  // Expected failure: a fix was proposed in #4621.
  it.failing("loads a source once with an inline onError", async () => {
    const onError = jest.fn();
    const { result, render, unmount } = mount(onError);
    await render("a.svg");
    expect(mockFetch).toHaveBeenCalledTimes(1);
    expect(result.svg).toEqual({ svg: '<svg id="a.svg" />' });
    await render("b.svg");
    expect(mockFetch).toHaveBeenCalledTimes(2);
    expect(result.svg).toEqual({ svg: '<svg id="b.svg" />' });
    expect(onError).not.toHaveBeenCalled();
    unmount();
  });

  // Expected failure: a fix was proposed in #4621.
  it.failing("returns null without a source", async () => {
    const onError = jest.fn();
    const { result, render, unmount } = mount(onError);
    await render(null);
    expect(result.svg).toBeNull();
    await render("a.svg");
    expect(result.svg).toEqual({ svg: '<svg id="a.svg" />' });
    await render(null);
    expect(result.svg).toBeNull();
    expect(mockFetch).toHaveBeenCalledTimes(1);
    expect(onError).not.toHaveBeenCalled();
    unmount();
  });

  it("reports an error once with an inline onError", async () => {
    const onError = jest.fn();
    const { result, render, unmount } = mount(onError);
    await render("missing.svg");
    expect(mockFetch).toHaveBeenCalledTimes(1);
    expect(onError).toHaveBeenCalledTimes(1);
    expect(result.svg).toBeNull();
    unmount();
  });
});

/**
 * @jest-environment jsdom
 */
import React, { act } from "react";
import type { ReactElement } from "react";
import { createRoot } from "react-dom/client";

import type { SkImage } from "../../skia/types";
import type { NativeProps } from "../../specs/SkiaImageViewNativeComponent";
import { SkiaImageView } from "../SkiaImageView";
import { SkiaViewApi } from "../api";
import type { SkiaImageViewProps } from "../types";

// The image fills the content box, and no platform shows children above it.
type TakesChildren = "children" extends keyof SkiaImageViewProps ? true : false;
const takesChildren: TakesChildren = false;

// The owner is handed an Error, as useImage's onError is.
type OnErrorArgument = Parameters<
  NonNullable<SkiaImageViewProps["onError"]>
>[0];
const handsAnError: OnErrorArgument extends Error ? true : false = true;

type OnLoadArguments = Parameters<NonNullable<SkiaImageViewProps["onLoad"]>>;
const handsNothingOnLoad: OnLoadArguments extends [] ? true : false = true;

// Every retain, release and id the native view was given, in order, each
// style it was given, and the event handlers of its latest render.
const mockLog: string[] = [];
const mockStyles: unknown[] = [];
let mockOnError: NativeProps["onError"];
let mockOnLoad: NativeProps["onLoad"];

jest.mock("../../specs/SkiaImageViewNativeComponent", () => ({
  __esModule: true,
  default: ({
    presentedImageId,
    style,
    onError,
    onLoad,
  }: {
    readonly presentedImageId: number;
    readonly style?: unknown;
    readonly onError?: NativeProps["onError"];
    readonly onLoad?: NativeProps["onLoad"];
  }) => {
    mockLog.push(`shows ${presentedImageId}`);
    mockStyles.push(style);
    mockOnError = onError;
    mockOnLoad = onLoad;
    return null;
  },
}));
jest.mock("../api", () => ({
  SkiaViewApi: {
    presentedImageId: (image: { id: number }) => image.id,
    retainPresentedImage: (image: { id: number }) =>
      mockLog.push(`retain ${image.id}`),
    releasePresentedImage: (id: number) => mockLog.push(`release ${id}`),
  },
}));

const makeImage = (id: number) => ({ id }) as unknown as SkImage;

const LOST_DEVICE =
  "SkiaImageView: could not draw a 16x16 image: the GPU device is lost";

// The native view telling JS that the image of `presentedImageId` could not
// be drawn.
const failNatively = async (presentedImageId: number, reason: string) => {
  const onError = mockOnError;
  if (onError === undefined) {
    throw new Error("the native view was given no onError");
  }
  await act(async () => {
    onError({
      nativeEvent: { presentedImageId, reason },
    } as Parameters<typeof onError>[0]);
  });
};

// The native view telling JS that it shows the image of `presentedImageId`.
const showNatively = async (presentedImageId: number) => {
  const onLoad = mockOnLoad;
  if (onLoad === undefined) {
    throw new Error("the native view was given no onLoad");
  }
  await act(async () => {
    onLoad({
      nativeEvent: { presentedImageId },
    } as Parameters<typeof onLoad>[0]);
  });
};

// Async acts: a view releases its image in a microtask, after the commit.
const mountView = async (element: ReactElement) => {
  const container = document.createElement("div");
  document.body.appendChild(container);
  const root = createRoot(container);
  await act(async () => root.render(element));
  return {
    rerender: (next: ReactElement) => act(async () => root.render(next)),
    unmount: async () => {
      await act(async () => root.unmount());
      container.remove();
    },
  };
};

beforeAll(() => {
  Object.assign(globalThis, { IS_REACT_ACT_ENVIRONMENT: true });
});

beforeEach(() => {
  mockLog.length = 0;
  mockStyles.length = 0;
  mockOnError = undefined;
  mockOnLoad = undefined;
});

describe("SkiaImageView on native", () => {
  it("takes no children", () => {
    expect(takesChildren).toBe(false);
  });

  it("hands its owner an Error", () => {
    expect(handsAnError).toBe(true);
  });

  it("tells its owner why its image could not be drawn", async () => {
    const onError = jest.fn();
    const view = await mountView(
      <SkiaImageView image={makeImage(7)} onError={onError} />
    );
    await failNatively(7, LOST_DEVICE);
    expect(onError.mock.calls).toEqual([[new Error(LOST_DEVICE)]]);
    await view.unmount();
  });

  // A failure the native view sent before it changed to the next image can
  // reach JS after the change.
  it("tells its owner nothing of an image it no longer shows", async () => {
    const onError = jest.fn();
    const view = await mountView(
      <SkiaImageView image={makeImage(7)} onError={onError} />
    );
    await view.rerender(
      <SkiaImageView image={makeImage(8)} onError={onError} />
    );
    await failNatively(7, LOST_DEVICE);
    expect(onError).not.toHaveBeenCalled();
    await view.unmount();
  });

  it("hands its owner's onLoad nothing", () => {
    expect(handsNothingOnLoad).toBe(true);
  });

  it("tells its owner when its image is shown", async () => {
    const onLoad = jest.fn();
    const view = await mountView(
      <SkiaImageView image={makeImage(7)} onLoad={onLoad} />
    );
    await showNatively(7);
    expect(onLoad.mock.calls).toEqual([[]]);
    await view.unmount();
  });

  it("tells its owner nothing of the drawing of an image it no longer shows", async () => {
    const onLoad = jest.fn();
    const view = await mountView(
      <SkiaImageView image={makeImage(7)} onLoad={onLoad} />
    );
    await view.rerender(<SkiaImageView image={makeImage(8)} onLoad={onLoad} />);
    await showNatively(7);
    expect(onLoad).not.toHaveBeenCalled();
    await view.unmount();
  });

  it("retains the image it shows and releases it by id on unmount", async () => {
    const view = await mountView(<SkiaImageView image={makeImage(7)} />);
    await view.unmount();
    expect(mockLog).toEqual(["shows 7", "retain 7", "release 7"]);
  });

  it("retains the next image before releasing the one it showed", async () => {
    const view = await mountView(<SkiaImageView image={makeImage(7)} />);
    await view.rerender(<SkiaImageView image={makeImage(8)} />);
    await view.unmount();
    expect(mockLog).toEqual([
      "shows 7",
      "retain 7",
      "shows 8",
      "retain 8",
      "release 7",
      "release 8",
    ]);
  });

  // A list re-keying its rows: the image never loses its last retain, so its
  // bitmap is neither discarded nor drawn again.
  it("keeps an image retained as it moves from one view to another in a commit", async () => {
    const view = await mountView(
      <SkiaImageView key="first" image={makeImage(7)} />
    );
    await view.rerender(<SkiaImageView key="second" image={makeImage(7)} />);
    await view.unmount();
    expect(mockLog).toEqual([
      "shows 7",
      "retain 7",
      "shows 7",
      "retain 7",
      "release 7",
      "release 7",
    ]);
  });

  // As React Native's Image puts `overflow: "hidden"` under the caller's style:
  // a style array's later entries win.
  it("clips its image to its rounded corners unless its style says otherwise", async () => {
    const view = await mountView(
      <SkiaImageView image={makeImage(7)} style={{ borderRadius: 8 }} />
    );
    await view.rerender(
      <SkiaImageView
        image={makeImage(7)}
        style={{ borderRadius: 8, overflow: "visible" }}
      />
    );
    await view.unmount();
    expect(mockStyles).toEqual([
      [{ overflow: "hidden" }, { borderRadius: 8 }],
      [{ overflow: "hidden" }, { borderRadius: 8, overflow: "visible" }],
    ]);
  });

  it("shows nothing for a null image and retains nothing", async () => {
    const view = await mountView(<SkiaImageView image={null} />);
    await view.unmount();
    expect(mockLog).toEqual(["shows 0"]);
  });

  // StrictMode runs the unmount cleanup once right after mount and the
  // effect again: every retain still meets its release.
  it("balances its retains under StrictMode's simulated unmount", async () => {
    const view = await mountView(
      <React.StrictMode>
        <SkiaImageView image={makeImage(7)} />
      </React.StrictMode>
    );
    await view.unmount();
    const retains = mockLog.filter((entry) => entry === "retain 7");
    const releases = mockLog.filter((entry) => entry === "release 7");
    expect(retains.length).toBe(2);
    expect(releases.length).toBe(2);
    expect(mockLog[mockLog.length - 1]).toBe("release 7");
  });

  // A development build made before SkiaImageView existed, running this
  // version's JavaScript.
  it("names a native build that predates it", async () => {
    const { presentedImageId } = SkiaViewApi;
    Reflect.deleteProperty(SkiaViewApi, "presentedImageId");
    try {
      await expect(
        mountView(<SkiaImageView image={makeImage(7)} />)
      ).rejects.toThrow(
        "React Native Skia: the native module does not provide SkiaImageView. " +
          "Rebuild the app so the native code matches the JavaScript."
      );
    } finally {
      Object.assign(SkiaViewApi, { presentedImageId });
    }
  });
});

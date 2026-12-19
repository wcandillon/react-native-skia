/**
 * @jest-environment jsdom
 */
import React, { act } from "react";
import { createRoot } from "react-dom/client";
import type { SharedValue } from "react-native-reanimated";

import type { SkImage } from "../../../skia/types";
import type * as Hook from "../useAnimatedImageValue";

type FrameCallback = (info: { timestamp: number }) => void;

const mockFrameCallback: { current: FrameCallback | null } = { current: null };
const mockAnimatedImage: { current: object | null } = { current: null };

jest.mock("../ReanimatedProxy", () => ({
  __esModule: true,
  default: {
    useSharedValue: <T,>(initial: T) =>
      require("react").useState(() => ({ value: initial }))[0],
    useFrameCallback: (callback: FrameCallback) => {
      mockFrameCallback.current = callback;
    },
  },
}));

jest.mock("../../../skia/core/AnimatedImage", () => ({
  useAnimatedImage: () => mockAnimatedImage.current,
}));

/**
 * What SkAnimatedImage does with the durations of its frames: the first frame
 * is decoded with the image, and the duration is -1 from the last frame of an
 * animation that does not repeat.
 */
const makeAnimatedImage = (durations: number[], repeats = true) => {
  let index = 0;
  const isFinished = () => !repeats && index === durations.length - 1;
  return {
    decodeNextFrame: jest.fn(() => {
      if (!isFinished()) {
        index = (index + 1) % durations.length;
      }
      return isFinished() ? -1 : durations[index];
    }),
    currentFrameDuration: () => (isFinished() ? -1 : durations[index]),
    getCurrentFrame: () => ({ index, dispose: jest.fn() }),
  };
};

/**
 * Runs the hook for `duration` ms at 100 frames per second. Returns the time
 * at which each image of the animation got on screen.
 */
const play = async (
  image: object,
  duration: number,
  paused?: SharedValue<boolean>
) => {
  const { useAnimatedImageValue } =
    require("../useAnimatedImageValue") as typeof Hook;
  mockAnimatedImage.current = image;
  let frame!: SharedValue<SkImage | null>;
  const Player = () => {
    frame = useAnimatedImageValue(null, paused);
    return null;
  };
  const root = createRoot(document.createElement("div"));
  await act(async () => {
    root.render(<Player />);
  });
  const start = 5000;
  const shown: [number, number][] = [];
  for (let time = 0; time <= duration; time += 10) {
    mockFrameCallback.current!({ timestamp: start + time });
    const { index } = frame.value as unknown as { index: number };
    if (shown.length === 0 || shown[shown.length - 1][1] !== index) {
      shown.push([time, index]);
    }
  }
  await act(async () => {
    root.unmount();
  });
  return shown;
};

describe("useAnimatedImageValue", () => {
  beforeAll(() => {
    (
      globalThis as { IS_REACT_ACT_ENVIRONMENT?: boolean }
    ).IS_REACT_ACT_ENVIRONMENT = true;
  });

  it("shows each frame for its own duration, from the first one", async () => {
    const shown = await play(makeAnimatedImage([300, 50, 100]), 500);
    expect(shown).toEqual([
      [0, 0],
      [300, 1],
      [350, 2],
      [450, 0],
    ]);
  });

  it("uses a default duration for the frames that have none", async () => {
    const shown = await play(makeAnimatedImage([0, 0]), 130);
    expect(shown).toEqual([
      [0, 0],
      [60, 1],
      [120, 0],
    ]);
  });

  it("stays on the last frame of an animation that does not repeat", async () => {
    const image = makeAnimatedImage([100, 100], false);
    const shown = await play(image, 1000);
    expect(shown).toEqual([
      [0, 0],
      [100, 1],
    ]);
    expect(image.decodeNextFrame).toHaveBeenCalledTimes(1);
  });

  it("shows the first frame while it is paused", async () => {
    const paused = { value: true } as SharedValue<boolean>;
    const shown = await play(makeAnimatedImage([100, 100]), 500, paused);
    expect(shown).toEqual([[0, 0]]);
  });
});

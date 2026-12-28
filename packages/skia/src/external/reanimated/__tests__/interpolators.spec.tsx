/**
 * @jest-environment jsdom
 */
import React, { act } from "react";
import { createRoot } from "react-dom/client";
import type { SharedValue } from "react-native-reanimated";

import type { SkPoint } from "../../../skia/types";
import { useVectorInterpolation } from "../interpolators";

// The reaction runs when it starts, and starts again when its dependencies
// change.
jest.mock("../ReanimatedProxy", () => {
  const { useEffect, useState } = require("react") as typeof React;
  return {
    __esModule: true,
    default: {
      useSharedValue: <T,>(initial: T) =>
        useState(() => ({ value: initial }))[0],
      useAnimatedReaction: <T,>(
        prepare: () => T,
        react: (value: T) => void,
        dependencies: unknown[]
      ) => {
        // eslint-disable-next-line react-hooks/exhaustive-deps
        useEffect(() => react(prepare()), dependencies);
      },
    },
  };
});

jest.mock("../../../renderer/Offscreen", () => ({
  isOnMainThread: () => true,
}));

jest.mock("../../../skia", () => ({
  Skia: { Point: (x: number, y: number) => ({ x, y }) },
}));

const input = [0, 1];
const output = [
  { x: 0, y: 0 },
  { x: 100, y: 200 },
];

describe("useVectorInterpolation", () => {
  beforeAll(() => {
    Object.assign(globalThis, { IS_REACT_ACT_ENVIRONMENT: true });
  });

  it("follows the shared value it is given", () => {
    const a = { value: 0.25 } as SharedValue<number>;
    const b = { value: 0.75 } as SharedValue<number>;
    let result!: SharedValue<SkPoint>;
    const Probe = ({ value }: { value: SharedValue<number> }) => {
      result = useVectorInterpolation(value, input, output);
      return null;
    };
    const root = createRoot(document.createElement("div"));
    act(() => root.render(<Probe value={a} />));
    expect(result.value).toEqual({ x: 25, y: 50 });
    act(() => root.render(<Probe value={b} />));
    expect(result.value).toEqual({ x: 75, y: 150 });
    act(() => root.unmount());
  });
});

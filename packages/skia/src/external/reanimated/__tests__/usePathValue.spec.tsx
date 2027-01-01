import path from "path";

import React from "react";
import { renderToStaticMarkup } from "react-dom/server";

import type { SkPath, SkPathBuilder } from "../../../skia/types";
import type * as Interpolators from "../interpolators";

interface MockSharedValue {
  _isReanimatedSharedValue: true;
  value: unknown;
}
type MockWorklet = (() => unknown) & { __closure: object };

let mockUpdater: MockWorklet;
const mockShared = (value: unknown): MockSharedValue => ({
  _isReanimatedSharedValue: true,
  value,
});
const mockIsSharedValue = (value: unknown): value is MockSharedValue =>
  (value as MockSharedValue | undefined)?._isReanimatedSharedValue === true;

jest.mock("../ReanimatedProxy", () => ({
  __esModule: true,
  default: {
    isSharedValue: mockIsSharedValue,
    useSharedValue: mockShared,
    useDerivedValue: (updater: MockWorklet) => {
      mockUpdater = updater;
      return mockShared(updater());
    },
  },
}));

jest.mock("../../../renderer/Offscreen", () => ({
  isOnMainThread: () => true,
}));

// A path is the list of the numbers it was built with.
jest.mock("../../../skia", () => ({
  Skia: {
    Path: { Make: () => [] },
    PathBuilder: {
      Make: () => {
        let points: number[] = [];
        return {
          reset: () => (points = []),
          moveTo: (x: number, y: number) => points.push(x, y),
          build: () => [...points],
        };
      },
    },
  },
}));

// ts-jest leaves the worklets alone: this compiles the hook as Metro does, to
// give its worklet a closure.
const loadInterpolators = () => {
  const file = path.resolve(__dirname, "../interpolators.ts");
  // It comes with react-native.
  // eslint-disable-next-line import/no-extraneous-dependencies
  const { code } = require("@babel/core").transformFileSync(file, {
    babelrc: false,
    configFile: false,
    presets: [require.resolve("@babel/preset-typescript")],
    plugins: [
      require.resolve("react-native-worklets/plugin"),
      require.resolve("@babel/plugin-transform-modules-commonjs"),
    ],
  });
  const exports = {};
  new Function("require", "exports", code)(
    (id: string) =>
      require(id.startsWith(".") ? path.resolve(path.dirname(file), id) : id),
    exports
  );
  return exports as typeof Interpolators;
};

// The shared values that Reanimated finds in a closure: it looks into arrays
// and plain objects, not into other worklets.
const getInputs = (value: unknown): MockSharedValue[] => {
  if (mockIsSharedValue(value)) {
    return [value];
  }
  return Array.isArray(value) ||
    (value && Object.getPrototypeOf(value) === Object.prototype)
    ? Object.values(value as object).flatMap(getInputs)
    : [];
};

const worklet = <T extends (...args: never[]) => unknown>(
  fn: T,
  closure: object
) => Object.assign(fn, { __closure: closure });

describe("usePathValue", () => {
  it("depends on what its callbacks read, and not on its own result", () => {
    const { usePathValue } = loadInterpolators();
    const x = mockShared(1);
    const y = mockShared(10);
    const scale = mockShared(2);
    const getY = worklet(() => y.value as number, { y });
    const build = worklet(
      (builder: SkPathBuilder) => {
        builder.moveTo(x.value as number, getY());
      },
      { x, getY }
    );
    const transform = worklet(
      (p: SkPath) =>
        (p as unknown as number[]).map(
          (v) => v * (scale.value as number)
        ) as unknown as SkPath,
      { scale }
    );
    let result: unknown;
    const Probe = () => {
      result = usePathValue(build, undefined, transform);
      return null;
    };
    renderToStaticMarkup(<Probe />);
    expect((result as MockSharedValue).value).toEqual([2, 20]);

    const inputs = getInputs(mockUpdater.__closure);
    // toContain compares by identity.
    expect(inputs).toContain(x);
    expect(inputs).toContain(y);
    expect(inputs).toContain(scale);
    expect(inputs).not.toContain(result);
  });
});

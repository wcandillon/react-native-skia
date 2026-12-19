/**
 * @jest-environment jsdom
 */
import path from "path";

import React, { act } from "react";
import { createRoot } from "react-dom/client";
import type { SharedValue } from "react-native-reanimated";

import type { SkPath, SkPathBuilder } from "../../../skia/types";
import type * as Interpolators from "../interpolators";

// What Reanimated does of useDerivedValue: the worklet runs in the frame that
// follows the mount, then in the ones that follow a change of one of the shared
// values in its closure, arrays and plain objects included.
interface MockSharedValue {
  _isReanimatedSharedValue: true;
  value: unknown;
  listeners: Set<() => void>;
}
type MockWorklet = (() => unknown) & { __closure?: unknown };
const mockDirty = new Set<() => void>();

const mockMakeMutable = (initial: unknown): MockSharedValue => {
  let current = initial;
  const listeners = new Set<() => void>();
  return {
    _isReanimatedSharedValue: true,
    listeners,
    get value() {
      return current;
    },
    set value(next) {
      current = next;
      listeners.forEach((listener) => listener());
    },
  };
};

const mockIsSharedValue = (value: unknown): value is MockSharedValue =>
  (value as MockSharedValue | undefined)?._isReanimatedSharedValue === true;

const mockExtractInputs = (value: unknown): MockSharedValue[] => {
  if (mockIsSharedValue(value)) {
    return [value];
  }
  return Array.isArray(value) ||
    (value && Object.getPrototypeOf(value) === Object.prototype)
    ? Object.values(value as object).flatMap(mockExtractInputs)
    : [];
};

jest.mock("../ReanimatedProxy", () => {
  const { useEffect, useState } = require("react") as typeof React;
  return {
    __esModule: true,
    default: {
      isSharedValue: mockIsSharedValue,
      useSharedValue: (initial: unknown) =>
        useState(() => mockMakeMutable(initial))[0],
      useDerivedValue: (updater: MockWorklet) => {
        const [result] = useState(() => mockMakeMutable(updater()));
        useEffect(() => {
          const inputs = mockExtractInputs(updater.__closure);
          const run = () => {
            result.value = updater();
          };
          const listener = () => mockDirty.add(run);
          inputs.forEach((input) => input.listeners.add(listener));
          mockDirty.add(run);
          return () => {
            inputs.forEach((input) => input.listeners.delete(listener));
            mockDirty.delete(run);
          };
        });
        return result;
      },
    },
  };
});

jest.mock("../../../renderer/Offscreen", () => ({
  isOnMainThread: () => true,
}));

// A path is the list of the verbs it was built with.
jest.mock("../../../skia", () => ({
  Skia: {
    Path: { Make: () => [] },
    PathBuilder: {
      Make: () => {
        let verbs: unknown[] = [];
        return {
          reset: () => {
            verbs = [];
          },
          addPath: (other: unknown[]) => verbs.push(...other),
          moveTo: (x: number, y: number) => verbs.push([x, y]),
          build: () => [...verbs],
        };
      },
    },
  },
}));

const nextFrame = () => {
  const mappers = [...mockDirty];
  mockDirty.clear();
  mappers.forEach((run) => run());
};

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

// The worklets of an app, as the Babel plugin outputs them.
const worklet = <T extends (...args: never[]) => unknown>(
  fn: T,
  closure: object
) => Object.assign(fn, { __closure: closure });

const { usePathValue } = loadInterpolators();

const mount = (usePath: () => SharedValue<SkPath>) => {
  const result: { current: SharedValue<SkPath> | null } = { current: null };
  const Probe = () => {
    result.current = usePath();
    return null;
  };
  const root = createRoot(document.createElement("div"));
  act(() => root.render(<Probe />));
  return {
    path: result.current!,
    unmount: () => act(() => root.unmount()),
  };
};

describe("usePathValue", () => {
  beforeAll(() => {
    Object.assign(globalThis, { IS_REACT_ACT_ENVIRONMENT: true });
  });

  beforeEach(() => {
    mockDirty.clear();
  });

  // Expected failure: a fix was proposed in #4607.
  it.failing("only runs when a shared value of the callback changes", () => {
    const x = mockMakeMutable(1);
    const build = jest.fn((builder: SkPathBuilder) => {
      builder.moveTo(x.value as number, 0);
    });
    const { path: result, unmount } = mount(() =>
      usePathValue(worklet(build, { x }))
    );
    nextFrame();
    expect(result.value).toEqual([[1, 0]]);
    build.mockClear();
    for (let i = 0; i < 5; i++) {
      nextFrame();
    }
    expect(build).not.toHaveBeenCalled();

    x.value = 2;
    for (let i = 0; i < 5; i++) {
      nextFrame();
    }
    expect(build).toHaveBeenCalledTimes(1);
    expect(result.value).toEqual([[2, 0]]);
    unmount();
  });

  it("tracks the shared values of nested worklets and of the transform", () => {
    const x = mockMakeMutable(1);
    const y = mockMakeMutable(10);
    const scale = mockMakeMutable(1);
    const point = worklet(
      () => [x.value as number, y.value as number] as const,
      { x, values: [{ y }] }
    );
    const { path: result, unmount } = mount(() =>
      usePathValue(
        worklet((builder: SkPathBuilder) => builder.moveTo(...point()), {
          point,
        }),
        [[0, 0]] as unknown as SkPath,
        worklet(
          (p: SkPath) =>
            (p as unknown as number[][]).map((verb) =>
              verb.map((v) => v * (scale.value as number))
            ) as unknown as SkPath,
          { scale }
        )
      )
    );
    nextFrame();
    expect(result.value).toEqual([
      [0, 0],
      [1, 10],
    ]);
    x.value = 2;
    nextFrame();
    y.value = 20;
    nextFrame();
    scale.value = 2;
    nextFrame();
    expect(result.value).toEqual([
      [0, 0],
      [4, 40],
    ]);
    unmount();
  });
});

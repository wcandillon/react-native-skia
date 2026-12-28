/**
 * @jest-environment jsdom
 */
import React, { act } from "react";
import { createRoot } from "react-dom/client";

import type { SkData } from "../../types";
import { useLoading } from "../Data";

jest.mock("../../Skia", () => ({ Skia: {} }));
jest.mock("../../../Platform", () => ({ Platform: {} }));

const deferred = () => {
  let resolve!: (value: SkData) => void;
  let reject!: (err: Error) => void;
  const promise = new Promise<SkData>((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
};

// Mounts useLoading on a source whose loads a test ends, in any order.
const mount = () => {
  const loads: Record<string, ReturnType<typeof deferred>> = {
    a: deferred(),
    b: deferred(),
  };
  const onError = jest.fn();
  const result: { data: SkData | null } = { data: null };
  const Probe = ({ source }: { source: string }) => {
    result.data = useLoading(source, () => loads[source].promise, onError);
    return null;
  };
  const root = createRoot(document.createElement("div"));
  return {
    loads,
    onError,
    result,
    render: (source: string) =>
      act(async () => root.render(<Probe source={source} />)),
    unmount: () => act(async () => root.unmount()),
  };
};

const a = { name: "a" } as unknown as SkData;
const b = { name: "b" } as unknown as SkData;

describe("useLoading", () => {
  beforeAll(() => {
    Object.assign(globalThis, { IS_REACT_ACT_ENVIRONMENT: true });
  });

  it("ignores the load of a previous source", async () => {
    const { loads, result, render, unmount } = mount();
    await render("a");
    await render("b");
    await act(async () => loads.b.resolve(b));
    expect(result.data).toBe(b);
    await act(async () => loads.a.resolve(a));
    expect(result.data).toBe(b);
    await unmount();
  });

  it("keeps the data when the load of a previous source fails", async () => {
    const { loads, onError, result, render, unmount } = mount();
    await render("a");
    await render("b");
    await act(async () => loads.b.resolve(b));
    await act(async () => loads.a.reject(new Error("a")));
    expect(result.data).toBe(b);
    expect(onError).toHaveBeenCalledTimes(1);
    await unmount();
  });

  it("keeps the previous data until the new source is loaded", async () => {
    const { loads, result, render, unmount } = mount();
    await render("a");
    await act(async () => loads.a.resolve(a));
    await render("b");
    expect(result.data).toBe(a);
    await act(async () => loads.b.resolve(b));
    expect(result.data).toBe(b);
    await unmount();
  });
});

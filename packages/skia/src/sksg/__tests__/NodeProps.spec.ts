import { importSkia } from "../../renderer/__tests__/setup";
import { copyProps, sameProps } from "../NodeProps";

const same = (a: object, b: object) => sameProps(copyProps(a), b);

describe("NodeProps", () => {
  it("compares primitives, and the props each side declares", () => {
    expect(same({ color: "red", cx: 1 }, { color: "red", cx: 1 })).toBe(true);
    expect(same({ cx: 1, r: 4 }, { cx: 1, r: 5 })).toBe(false);
    expect(same({ r: 4 }, { cx: 1, r: 4 })).toBe(false);
    expect(same({ cx: undefined, r: 4 }, { r: 4 })).toBe(false);
    expect(same({ r: 5, start: undefined }, { r: 5, end: 0.5 })).toBe(false);
    expect(same({ r: null }, { r: {} })).toBe(false);
  });

  it("leaves children out", () => {
    expect(copyProps({ children: "a", r: 4 })).toEqual({ r: 4 });
    expect(same({ children: "a", r: 4 }, { children: "b", r: 4 })).toBe(true);
    expect(same({ r: 4 }, { children: [], r: 4 })).toBe(true);
    expect(same({ a: { children: 1 } }, { a: { children: 2 } })).toBe(false);
  });

  it("compares arrays and plain objects by contents", () => {
    const props = () => ({
      transform: [{ translateX: 1 }, { rotate: 2 }],
      uniforms: { size: [1, 2], on: true },
    });
    expect(same(props(), props())).toBe(true);
    expect(same({ p: [1, 2] }, { p: [1, 3] })).toBe(false);
    expect(same({ p: [1, 2] }, { p: [1] })).toBe(false);
    expect(same({ p: [] }, { p: {} })).toBe(false);
    expect(same({ p: {} }, { p: [] })).toBe(false);
    expect(same({ p: { x: 1 } }, { p: { y: 1 } })).toBe(false);
  });

  it("notices what was changed in place", () => {
    const points = [{ x: 1, y: 1 }];
    const kept = copyProps({ points });
    points[0].x = 5;
    expect(sameProps(kept, { points })).toBe(false);
    expect(sameProps(kept, { points: [...points] })).toBe(false);
  });

  it("goes by identity for what it does not copy", () => {
    const long = new Array(65).fill(0);
    expect(same({ long }, { long })).toBe(true);
    expect(same({ long }, { long: [...long] })).toBe(false);
    const typed = new Float32Array(2);
    expect(same({ typed }, { typed })).toBe(true);
    expect(same({ typed }, { typed: new Float32Array(2) })).toBe(false);
    // May have been changed since.
    expect(same({ u: { typed } }, { u: { typed } })).toBe(false);
    expect(same({ u: { long } }, { u: { long } })).toBe(false);
    const deep = () => ({ a: { b: { c: { d: { e: { f: 1 } } } } } });
    expect(same(deep(), deep())).toBe(false);
  });

  it("keeps shared values as they are", () => {
    const value = { _isReanimatedSharedValue: true, value: 1 };
    const other = { ...value };
    const kept = copyProps({ r: value, transform: [{ scale: value }] }) as {
      r: object;
    };
    expect(kept.r).toBe(value);
    expect(sameProps(kept, { r: value, transform: [{ scale: value }] })).toBe(
      true
    );
    expect(sameProps(kept, { r: other, transform: [{ scale: value }] })).toBe(
      false
    );
    expect(sameProps(kept, { r: value, transform: [{ scale: other }] })).toBe(
      false
    );
  });

  it("compares rects, points and rounded rects", () => {
    const { Skia } = importSkia();
    const rect = (x = 0) => Skia.XYWHRect(x, 0, 10, 10);
    const rrect = (r = 2) => Skia.RRectXY(rect(), r, r);
    expect(same({ rect: rect() }, { rect: rect() })).toBe(true);
    expect(same({ rect: rect() }, { rect: rect(1) })).toBe(false);
    expect(same({ p: Skia.Point(1, 2) }, { p: Skia.Point(1, 2) })).toBe(true);
    expect(same({ p: Skia.Point(1, 2) }, { p: Skia.Point(1, 3) })).toBe(false);
    expect(same({ r: rrect() }, { r: rrect() })).toBe(true);
    expect(same({ r: rrect() }, { r: rrect(3) })).toBe(false);
    expect(same({ r: rrect() }, { r: rect() })).toBe(false);
    expect(
      same({ r: { rect: rect(), rx: 1 } }, { r: { rect: rect(), rx: 1 } })
    ).toBe(true);
    const mutable = rect();
    mutable.setXYWH(0, 0, 10, 10);
    expect(same({ rect: mutable }, { rect: rect() })).toBe(false);
    expect(same({ rect: rect() }, { rect: mutable })).toBe(false);
    expect(same({ r: { rect: mutable } }, { r: { rect: mutable } })).toBe(
      false
    );
  });

  it("goes by identity for the other Skia objects", () => {
    const { Skia } = importSkia();
    const path = Skia.Path.Circle(5, 5, 5);
    expect(same({ path }, { path })).toBe(true);
    expect(same({ path }, { path: path.copy() })).toBe(false);
  });
});

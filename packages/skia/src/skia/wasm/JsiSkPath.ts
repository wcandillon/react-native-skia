import { readText } from "skia-wasm";

import type { FillType, PathCommand, SkPath, SkPoint, SkRect } from "../types";

import type { WebContext } from "./Host";
import { HostObject } from "./Host";
import { JsiSkPoint } from "./JsiSkPoint";
import { JsiSkRect } from "./JsiSkRect";

/** The numbers that follow each PathVerb in a command. */
export const argumentCount = [2, 2, 4, 5, 6, 0];

/** The bounds that sk_path_bounds left (x, y, width, height), as a rect. */
export const readBounds = (ctx: WebContext, at: number): SkRect => {
  const heap = ctx.module.HEAPF32;
  const i = at >> 2;
  return new JsiSkRect(ctx, heap[i], heap[i + 1], heap[i + 2], heap[i + 3]);
};

/** The x and y that an export left in its result. */
export const readPoint = (ctx: WebContext, at: number) => {
  const heap = ctx.module.HEAPF32;
  return { x: heap[at >> 2], y: heap[(at >> 2) + 1] };
};

/**
 * A path: a skwasm::PathObject (a builder and its last snapshot). The API
 * only reads it; a PathBuilder makes and edits them.
 */
export class JsiSkPath extends HostObject<"Path"> implements SkPath {
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "Path", (p) => ctx.module._sk_path_delete(p));
  }

  /** A path from an export that returns null when there is none. */
  static orNull(ctx: WebContext, pointer: number): SkPath | null {
    return pointer === 0 ? null : new JsiSkPath(ctx, pointer);
  }

  private get m() {
    return this.ctx.module;
  }

  private get p() {
    return HostObject.fromValue(this);
  }

  countPoints() {
    return this.m._sk_path_count_points(this.p);
  }

  computeTightBounds(): SkRect {
    return readBounds(this.ctx, this.m._sk_path_bounds(this.p, 1));
  }

  contains(x: number, y: number) {
    return this.m._sk_path_contains(this.p, x, y) !== 0;
  }

  copy(): SkPath {
    return new JsiSkPath(this.ctx, this.m._sk_path_copy(this.p));
  }

  equals(other: SkPath) {
    return this.m._sk_path_equals(this.p, HostObject.fromValue(other)) !== 0;
  }

  getBounds(): SkRect {
    return readBounds(this.ctx, this.m._sk_path_bounds(this.p, 0));
  }

  getFillType(): FillType {
    return this.m._sk_path_fill_type(this.p);
  }

  getPoint(index: number): SkPoint {
    const { x, y } = readPoint(this.ctx, this.m._sk_path_point(this.p, index));
    return new JsiSkPoint(this.ctx, x, y);
  }

  isEmpty() {
    return this.m._sk_path_is_empty(this.p) !== 0;
  }

  isVolatile() {
    return this.m._sk_path_is_volatile(this.p) !== 0;
  }

  getLastPt() {
    return readPoint(this.ctx, this.m._sk_path_last_point(this.p));
  }

  toSVGString() {
    return readText(this.m, this.m._sk_path_to_svg(this.p));
  }

  isInterpolatable(path2: SkPath): boolean {
    const other = HostObject.fromValue(path2);
    return this.m._sk_path_is_interpolatable(this.p, other) !== 0;
  }

  // This path weighted by `weight`, `end` by 1 - weight.
  interpolate(end: SkPath, weight: number): SkPath | null {
    const other = HostObject.fromValue(end);
    return JsiSkPath.orNull(
      this.ctx,
      this.m._sk_path_weighted(this.p, other, weight)
    );
  }

  toCmds(): PathCommand[] {
    const count = this.m._sk_path_commands(this.p);
    const at = this.m._sk_path_commands_data() >> 2;
    const data = this.m.HEAPF32.slice(at, at + count);
    const cmds: PathCommand[] = [];
    let i = 0;
    while (i < data.length) {
      const length = 1 + argumentCount[data[i]];
      cmds.push(Array.from(data.subarray(i, i + length)));
      i += length;
    }
    return cmds;
  }
}

import type { SkRect } from "../types";

import type { WebContext } from "./Host";
import { BaseHostObject } from "./Host";

/** A rect lives in JS: left, top, right, bottom. */
export class JsiSkRect extends BaseHostObject<"Rect"> implements SkRect {
  readonly ref: Float32Array;
  private isMutated = false;

  /** Left, top, right and bottom, for a call into wasm. */
  static fromValue(rect: SkRect): Float32Array {
    if (rect instanceof JsiSkRect) {
      return rect.ref;
    }
    return Float32Array.of(
      rect.x,
      rect.y,
      rect.x + rect.width,
      rect.y + rect.height
    );
  }

  static fromLTRB(
    ctx: WebContext,
    left: number,
    top: number,
    right: number,
    bottom: number
  ) {
    return new JsiSkRect(ctx, left, top, right - left, bottom - top);
  }

  constructor(
    ctx: WebContext,
    x: number,
    y: number,
    width: number,
    height: number
  ) {
    super(ctx, "Rect");
    this.ref = Float32Array.of(x, y, x + width, y + height);
  }

  setXYWH(x: number, y: number, width: number, height: number): void {
    this.isMutated = true;
    this.ref[0] = x;
    this.ref[1] = y;
    this.ref[2] = x + width;
    this.ref[3] = y + height;
  }

  // A rect that was ever changed in place equals nothing (see NodeProps.ts).
  equals(other: JsiSkRect): boolean {
    return (
      !this.isMutated &&
      !other.isMutated &&
      this.ref.every((value, i) => value === other.ref[i])
    );
  }

  get x() {
    return this.ref[0];
  }

  get y() {
    return this.ref[1];
  }

  get width() {
    return this.ref[2] - this.ref[0];
  }

  get height() {
    return this.ref[3] - this.ref[1];
  }
}

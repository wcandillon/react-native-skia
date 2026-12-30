import type { InputRRect, SkRect, SkRRect } from "../types";

import type { WebContext } from "./Host";
import { BaseHostObject } from "./Host";
import { JsiSkRect } from "./JsiSkRect";

/**
 * A rounded rect lives in JS. For a call into wasm it is twelve floats: the
 * rect (left, top, right, bottom), then x and y radii of the top left, top
 * right, bottom right and bottom left corners.
 */
export class JsiSkRRect extends BaseHostObject<"RRect"> implements SkRRect {
  readonly ref: Float32Array;

  static fromValue(rrect: InputRRect): Float32Array {
    if (rrect instanceof JsiSkRRect) {
      return rrect.ref;
    }
    const r = JsiSkRect.fromValue(rrect.rect);
    if (
      "topLeft" in rrect &&
      "topRight" in rrect &&
      "bottomRight" in rrect &&
      "bottomLeft" in rrect
    ) {
      return Float32Array.of(
        r[0],
        r[1],
        r[2],
        r[3],
        rrect.topLeft.x,
        rrect.topLeft.y,
        rrect.topRight.x,
        rrect.topRight.y,
        rrect.bottomRight.x,
        rrect.bottomRight.y,
        rrect.bottomLeft.x,
        rrect.bottomLeft.y
      );
    }
    const { rx, ry } = rrect;
    return Float32Array.of(
      r[0],
      r[1],
      r[2],
      r[3],
      rx,
      ry,
      rx,
      ry,
      rx,
      ry,
      rx,
      ry
    );
  }

  constructor(ctx: WebContext, rect: SkRect, rx: number, ry: number) {
    super(ctx, "RRect");
    // based on https://github.com/google/skia/blob/main/src/core/SkRRect.cpp#L51
    if (rx === Infinity || ry === Infinity) {
      rx = ry = 0;
    }
    if (rect.width < rx + rx || rect.height < ry + ry) {
      // At most one of these two divides will be by zero, and neither numerator is zero.
      const scale = Math.min(rect.width / (rx + rx), rect.height / (ry + ry));
      rx *= scale;
      ry *= scale;
    }
    const r = JsiSkRect.fromValue(rect);
    this.ref = Float32Array.of(
      r[0],
      r[1],
      r[2],
      r[3],
      rx,
      ry,
      rx,
      ry,
      rx,
      ry,
      rx,
      ry
    );
  }

  equals(other: JsiSkRRect): boolean {
    return this.ref.every((value, i) => value === other.ref[i]);
  }

  get rx() {
    return this.ref[4];
  }

  get ry() {
    return this.ref[5];
  }

  get rect() {
    return JsiSkRect.fromLTRB(
      this.ctx,
      this.ref[0],
      this.ref[1],
      this.ref[2],
      this.ref[3]
    );
  }
}

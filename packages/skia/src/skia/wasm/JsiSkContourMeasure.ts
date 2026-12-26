import type { SkContourMeasure } from "../types";

import type { WebContext } from "./Host";
import { HostObject, RefHostObject } from "./Host";
import { JsiSkPath } from "./JsiSkPath";
import { JsiSkPoint } from "./JsiSkPoint";

/** An SkContourMeasure, one reference. */
export class JsiSkContourMeasure
  extends RefHostObject<"ContourMeasure">
  implements SkContourMeasure
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "ContourMeasure");
  }

  getPosTan(distance: number): [position: JsiSkPoint, tangent: JsiSkPoint] {
    const m = this.ctx.module;
    const at =
      this.ctx.check(
        m._sk_contour_measure_pos_tan(HostObject.fromValue(this), distance)
      ) >> 2;
    const heap = m.HEAPF32;
    return [
      new JsiSkPoint(this.ctx, heap[at], heap[at + 1]),
      new JsiSkPoint(this.ctx, heap[at + 2], heap[at + 3]),
    ];
  }

  getSegment(startD: number, stopD: number, startWithMoveTo: boolean) {
    const path = this.ctx.module._sk_contour_measure_segment(
      HostObject.fromValue(this),
      startD,
      stopD,
      startWithMoveTo ? 1 : 0
    );
    return new JsiSkPath(this.ctx, this.ctx.check(path));
  }

  isClosed() {
    return (
      this.ctx.module._sk_contour_measure_is_closed(
        HostObject.fromValue(this)
      ) !== 0
    );
  }

  length() {
    return this.ctx.module._sk_contour_measure_length(
      HostObject.fromValue(this)
    );
  }
}

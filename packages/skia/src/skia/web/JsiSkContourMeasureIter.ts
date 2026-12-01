import type { SkPath } from "../types";
import type { SkContourMeasureIter } from "../types/ContourMeasure";

import type { WebContext } from "./Host";
import { HostObject } from "./Host";
import { JsiSkContourMeasure } from "./JsiSkContourMeasure";

/** An SkContourMeasureIter: it keeps its own copy of the path. */
export class JsiSkContourMeasureIter
  extends HostObject<"ContourMeasureIter">
  implements SkContourMeasureIter
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "ContourMeasureIter", (p) =>
      ctx.module._sk_contour_measure_iter_delete(p)
    );
  }

  static make(
    ctx: WebContext,
    path: SkPath,
    forceClosed: boolean,
    resScale: number
  ) {
    return new JsiSkContourMeasureIter(
      ctx,
      ctx.module._sk_contour_measure_iter_new(
        HostObject.fromValue(path),
        forceClosed ? 1 : 0,
        resScale
      )
    );
  }

  next() {
    const measure = this.ctx.module._sk_contour_measure_iter_next(
      HostObject.fromValue(this)
    );
    return measure === 0 ? null : new JsiSkContourMeasure(this.ctx, measure);
  }
}

import type { BlurStyle } from "../types";
import type { MaskFilterFactory } from "../types/MaskFilter";

import type { WebContext } from "./Host";
import { Host } from "./Host";
import { JsiSkMaskFilter } from "./JsiSkMaskFilter";

export class JsiSkMaskFilterFactory extends Host implements MaskFilterFactory {
  constructor(ctx: WebContext) {
    super(ctx);
  }

  // Skia makes no mask filter for a sigma that is not positive, which a
  // wrapper cannot hold (native passes it on as no filter).
  MakeBlur(style: BlurStyle, sigma: number, respectCTM: boolean) {
    const filter = this.ctx.module._sk_mask_filter_blur(
      style,
      sigma,
      respectCTM ? 1 : 0
    );
    if (filter === 0) {
      throw new Error(
        `MaskFilter.MakeBlur: the sigma must be greater than 0 (got ${sigma}).`
      );
    }
    return new JsiSkMaskFilter(this.ctx, filter);
  }
}

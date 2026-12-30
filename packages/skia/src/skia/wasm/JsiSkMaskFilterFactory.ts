import type { BlurStyle } from "../types";
import type { MaskFilterFactory } from "../types/MaskFilter";

import type { WebContext } from "./Host";
import { Host } from "./Host";
import { JsiSkMaskFilter } from "./JsiSkMaskFilter";

export class JsiSkMaskFilterFactory extends Host implements MaskFilterFactory {
  constructor(ctx: WebContext) {
    super(ctx);
  }

  // Skia makes no mask filter for a sigma that is not positive: the wrapper
  // is empty, and a paint takes it as no filter, as on native.
  MakeBlur(style: BlurStyle, sigma: number, respectCTM: boolean) {
    return new JsiSkMaskFilter(
      this.ctx,
      this.ctx.module._sk_mask_filter_blur(style, sigma, respectCTM ? 1 : 0)
    );
  }
}

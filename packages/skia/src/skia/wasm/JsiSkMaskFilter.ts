import type { SkMaskFilter } from "../types";

import type { WebContext } from "./Host";
import { RefHostObject } from "./Host";

export class JsiSkMaskFilter
  extends RefHostObject<"MaskFilter">
  implements SkMaskFilter
{
  // Without a pointer, the wrapper stands for no filter.
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "MaskFilter", pointer === 0);
  }
}

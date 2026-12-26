import type { SkMaskFilter } from "../types";

import type { WebContext } from "./Host";
import { RefHostObject } from "./Host";

export class JsiSkMaskFilter
  extends RefHostObject<"MaskFilter">
  implements SkMaskFilter
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "MaskFilter");
  }
}

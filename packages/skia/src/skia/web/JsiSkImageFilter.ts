import type { SkImageFilter } from "../types";

import type { WebContext } from "./Host";
import { RefHostObject } from "./Host";

export class JsiSkImageFilter
  extends RefHostObject<"ImageFilter">
  implements SkImageFilter
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "ImageFilter");
  }
}

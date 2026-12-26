import type { SkColorFilter } from "../types";

import type { WebContext } from "./Host";
import { RefHostObject } from "./Host";

export class JsiSkColorFilter
  extends RefHostObject<"ColorFilter">
  implements SkColorFilter
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "ColorFilter");
  }
}

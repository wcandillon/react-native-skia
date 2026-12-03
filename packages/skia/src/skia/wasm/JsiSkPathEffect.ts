import type { SkPathEffect } from "../types/PathEffect";

import type { WebContext } from "./Host";
import { RefHostObject } from "./Host";

/** An SkPathEffect, one reference. */
export class JsiSkPathEffect
  extends RefHostObject<"PathEffect">
  implements SkPathEffect
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "PathEffect");
  }
}

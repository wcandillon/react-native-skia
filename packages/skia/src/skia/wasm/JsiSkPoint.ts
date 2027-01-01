import type { SkPoint } from "../types";

import type { WebContext } from "./Host";
import { BaseHostObject } from "./Host";

export class JsiSkPoint extends BaseHostObject<"Point"> implements SkPoint {
  constructor(
    ctx: WebContext,
    readonly x: number,
    readonly y: number
  ) {
    super(ctx, "Point");
  }

  equals(other: JsiSkPoint): boolean {
    return this.x === other.x && this.y === other.y;
  }
}

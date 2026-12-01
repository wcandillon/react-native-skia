import type { SkVertices } from "../types";

import type { WebContext } from "./Host";
import { HostObject } from "./Host";
import { JsiSkRect } from "./JsiSkRect";

/** SkVertices* with one reference. */
export class JsiSkVertices
  extends HostObject<"Vertices">
  implements SkVertices
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "Vertices", (p) => ctx.module._sk_vertices_unref(p));
  }

  bounds() {
    const { module } = this.ctx;
    const at = module._sk_vertices_bounds(HostObject.fromValue(this)) >> 2;
    const heap = module.HEAPF32;
    return JsiSkRect.fromLTRB(
      this.ctx,
      heap[at],
      heap[at + 1],
      heap[at + 2],
      heap[at + 3]
    );
  }

  uniqueID() {
    return this.ctx.module._sk_vertices_unique_id(HostObject.fromValue(this));
  }
}

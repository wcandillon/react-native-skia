import type { SkSVG } from "../types";

import type { WebContext } from "./Host";
import { HostObject, RefHostObject } from "./Host";

/** An SkSVGDOM, which drawSvg() draws. */
export class JsiSkSVG extends RefHostObject<"SVG"> implements SkSVG {
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "SVG");
  }

  private size() {
    const { module } = this.ctx;
    const at = module._sk_svg_size(HostObject.fromValue(this)) >> 2;
    return [module.HEAPF32[at], module.HEAPF32[at + 1]];
  }

  width(): number {
    return this.size()[0];
  }

  height(): number {
    return this.size()[1];
  }
}

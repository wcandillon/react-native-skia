import type {
  ColorFilterFactory,
  SkColorFilter,
  InputColorMatrix,
  SkColor,
  BlendMode,
} from "../types";

import type { WebContext } from "./Host";
import { Host, HostObject, toBlendMode } from "./Host";
import { JsiSkColorFilter } from "./JsiSkColorFilter";

export class JsiSkColorFilterFactory
  extends Host
  implements ColorFilterFactory
{
  constructor(ctx: WebContext) {
    super(ctx);
  }

  private get m() {
    return this.ctx.module;
  }

  private filter(pointer: number) {
    return new JsiSkColorFilter(this.ctx, pointer);
  }

  MakeMatrix(cMatrix: InputColorMatrix) {
    // Twenty numbers: a shorter matrix is padded with zeros, as on native.
    const matrix = new Float32Array(20);
    matrix.set(Array.from(cMatrix).slice(0, 20));
    this.ctx.scratch.reset();
    return this.filter(
      this.m._sk_color_filter_matrix(this.ctx.scratch.floats(matrix))
    );
  }

  MakeBlend(color: SkColor, mode: BlendMode) {
    toBlendMode(mode);
    this.ctx.scratch.reset();
    return this.filter(
      this.m._sk_color_filter_blend_rn(this.ctx.scratch.floats(color), mode)
    );
  }

  MakeCompose(outer: SkColorFilter, inner: SkColorFilter) {
    return this.filter(
      this.m._sk_color_filter_compose(
        HostObject.fromValue(outer),
        HostObject.fromValue(inner)
      )
    );
  }

  MakeLerp(t: number, dst: SkColorFilter, src: SkColorFilter) {
    return this.filter(
      this.m._sk_color_filter_lerp(
        t,
        HostObject.fromValue(dst),
        HostObject.fromValue(src)
      )
    );
  }

  MakeLinearToSRGBGamma() {
    return this.filter(this.m._sk_color_filter_builtin(1));
  }

  MakeSRGBToLinearGamma() {
    return this.filter(this.m._sk_color_filter_builtin(2));
  }

  MakeLuma(): SkColorFilter {
    return this.filter(this.m._sk_color_filter_builtin(0));
  }
}

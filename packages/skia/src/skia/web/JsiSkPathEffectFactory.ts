import type {
  Path1DEffectStyle,
  PathEffectFactory,
  SkMatrix,
  SkPath,
  SkPathEffect,
} from "../types";
import { SkiaValidationError } from "../types/Errors";

import type { WebContext } from "./Host";
import { Host, HostObject } from "./Host";
import { JsiSkMatrix } from "./JsiSkMatrix";
import { JsiSkPathEffect } from "./JsiSkPathEffect";

export class JsiSkPathEffectFactory extends Host implements PathEffectFactory {
  constructor(ctx: WebContext) {
    super(ctx);
  }

  private get m() {
    return this.ctx.module;
  }

  /** For the factories that may return null: Skia made no effect. */
  private orNull(pointer: number): SkPathEffect | null {
    return pointer === 0 ? null : new JsiSkPathEffect(this.ctx, pointer);
  }

  /** For the factories that throw: Skia made no effect of these arguments. */
  private orThrow(pointer: number, message: string): SkPathEffect {
    if (pointer === 0) {
      throw new SkiaValidationError(message);
    }
    return new JsiSkPathEffect(this.ctx, pointer);
  }

  MakeCorner(radius: number) {
    return this.orNull(this.m._sk_path_effect_corner(radius));
  }

  MakeDash(intervals: number[], phase?: number) {
    this.ctx.scratch.reset();
    return this.orThrow(
      this.m._sk_path_effect_dash(
        this.ctx.scratch.floats(intervals),
        intervals.length,
        phase ?? 0
      ),
      "MakeDash: the intervals must be an even count of non-negative numbers whose sum is positive"
    );
  }

  MakeDiscrete(segLength: number, dev: number, seedAssist: number) {
    return this.orThrow(
      this.m._sk_path_effect_discrete(segLength, dev, seedAssist),
      "MakeDiscrete: segLength must be positive"
    );
  }

  MakeCompose(outer: SkPathEffect, inner: SkPathEffect) {
    return new JsiSkPathEffect(
      this.ctx,
      this.m._sk_path_effect_compose(
        HostObject.fromValue(outer),
        HostObject.fromValue(inner)
      )
    );
  }

  MakeSum(outer: SkPathEffect, inner: SkPathEffect) {
    return new JsiSkPathEffect(
      this.ctx,
      this.m._sk_path_effect_sum(
        HostObject.fromValue(outer),
        HostObject.fromValue(inner)
      )
    );
  }

  MakeLine2D(width: number, matrix: SkMatrix) {
    this.ctx.scratch.reset();
    return this.orThrow(
      this.m._sk_path_effect_line_2d(
        width,
        this.ctx.scratch.floats(JsiSkMatrix.fromValue(matrix))
      ),
      "MakeLine2D: the width must be 0 or more and the matrix invertible"
    );
  }

  MakePath1D(
    path: SkPath,
    advance: number,
    phase: number,
    style: Path1DEffectStyle
  ) {
    return this.orThrow(
      this.m._sk_path_effect_stamp(
        HostObject.fromValue(path),
        advance,
        phase,
        style
      ),
      "MakePath1D: the advance must be positive and the path not empty"
    );
  }

  MakePath2D(matrix: SkMatrix, path: SkPath) {
    this.ctx.scratch.reset();
    return this.orThrow(
      this.m._sk_path_effect_path_2d(
        this.ctx.scratch.floats(JsiSkMatrix.fromValue(matrix)),
        HostObject.fromValue(path)
      ),
      "MakePath2D: the matrix must be invertible"
    );
  }
}

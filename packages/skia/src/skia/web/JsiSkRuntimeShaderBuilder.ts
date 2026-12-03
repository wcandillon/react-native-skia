import type { SkRuntimeEffect, SkRuntimeShaderBuilder } from "../types";

import type { WebContext } from "./Host";
import { BaseHostObject, HostObject } from "./Host";

/**
 * The uniforms of a runtime effect, for an image filter of it. The block
 * lives in JS; the filter factories copy it into wasm.
 */
export class JsiSkRuntimeShaderBuilder
  extends BaseHostObject<"RuntimeShaderBuilder">
  implements SkRuntimeShaderBuilder
{
  /** The uniform block, as SkRuntimeEffect::uniformSize() bytes. */
  readonly uniforms: Float32Array;

  constructor(
    ctx: WebContext,
    readonly effect: SkRuntimeEffect
  ) {
    super(ctx, "RuntimeShaderBuilder");
    this.uniforms = new Float32Array(effect.getUniformFloatCount());
  }

  /** The pointer of the effect, for a call into wasm. */
  get effectPointer() {
    return HostObject.fromValue(this.effect);
  }

  // As SkRuntimeEffectBuilder::BuilderUniform::set: the floats are copied as
  // they are, and only into a uniform of the same size.
  setUniform(name: string, value: readonly number[]) {
    const count = this.effect.getUniformCount();
    for (let i = 0; i < count; i++) {
      if (this.effect.getUniformName(i) === name) {
        const { slot, columns, rows } = this.effect.getUniform(i);
        if (value.length === columns * rows) {
          this.uniforms.set(value, slot);
        }
        return;
      }
    }
  }
}

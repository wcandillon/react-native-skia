import { readText } from "skia-wasm";

import type { SkMatrix, SkShader } from "../types";
import type {
  SkRuntimeEffect,
  SkSLUniform,
} from "../types/RuntimeEffect/RuntimeEffect";

import type { WebContext } from "./Host";
import { HostObject, RefHostObject } from "./Host";
import { JsiSkMatrix } from "./JsiSkMatrix";
import { JsiSkShader } from "./JsiSkShader";

export class JsiSkRuntimeEffect
  extends RefHostObject<"RuntimeEffect">
  implements SkRuntimeEffect
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "RuntimeEffect");
  }

  private get m() {
    return this.ctx.module;
  }

  private get p() {
    return HostObject.fromValue(this);
  }

  source() {
    return readText(this.m, this.m._sk_runtime_effect_source(this.p));
  }

  makeShader(uniforms: number[], localMatrix?: SkMatrix) {
    return this.makeShaderWithChildren(uniforms, [], localMatrix);
  }

  makeShaderWithChildren(
    uniforms: number[],
    children?: SkShader[],
    localMatrix?: SkMatrix
  ) {
    const { scratch } = this.ctx;
    scratch.reset();
    const values = scratch.floats(uniforms);
    const shaders = children ?? [];
    const pointers = scratch.uint32s(
      shaders.map((child) => HostObject.fromValue(child))
    );
    const matrix = localMatrix
      ? scratch.floats(JsiSkMatrix.fromValue(localMatrix))
      : 0;
    return new JsiSkShader(
      this.ctx,
      this.m._sk_runtime_effect_make_shader(
        this.p,
        values,
        uniforms.length,
        pointers,
        shaders.length,
        matrix
      )
    );
  }

  getUniform(index: number): SkSLUniform {
    const at = this.ctx.check(this.m._sk_runtime_effect_uniform(this.p, index));
    const heap = this.m.HEAPF32;
    const i = at >> 2;
    return {
      columns: heap[i],
      rows: heap[i + 1],
      slot: heap[i + 2],
      isInteger: heap[i + 3] !== 0,
    };
  }

  getUniformCount() {
    return this.m._sk_runtime_effect_uniform_count(this.p);
  }

  getUniformFloatCount() {
    return this.m._sk_runtime_effect_uniform_size(this.p) / 4;
  }

  getUniformName(index: number) {
    const name = this.ctx.check(
      this.m._sk_runtime_effect_uniform_name(this.p, index)
    );
    return readText(this.m, name);
  }
}

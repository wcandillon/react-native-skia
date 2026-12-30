import type {
  BlendMode,
  SkColor,
  SkMatrix,
  SkPoint,
  SkShader,
  TileMode,
} from "../types";
import type { ShaderFactory } from "../types/Shader/ShaderFactory";

import type { WebContext } from "./Host";
import { Host, HostObject, toBlendMode } from "./Host";
import { JsiSkMatrix } from "./JsiSkMatrix";
import { JsiSkShader } from "./JsiSkShader";

export class JsiSkShaderFactory extends Host implements ShaderFactory {
  constructor(ctx: WebContext) {
    super(ctx);
  }

  private get m() {
    return this.ctx.module;
  }

  /** Colors, positions (0 for evenly spaced) and the local matrix in scratch. */
  private stops(
    colors: SkColor[],
    pos: number[] | null,
    localMatrix: SkMatrix | null | undefined
  ) {
    const { scratch } = this.ctx;
    scratch.reset();
    if (colors.length < 2) {
      throw new Error("colors must have at least 2 colors");
    }
    if (pos && pos.length !== 0 && pos.length !== colors.length) {
      throw new Error(
        "positions must be empty or have the same size as colors"
      );
    }
    const flat = new Float32Array(colors.length * 4);
    colors.forEach((color, i) => {
      for (let c = 0; c < 4; c++) {
        flat[i * 4 + c] = color[c];
      }
    });
    return {
      colors: scratch.floats(flat),
      positions: pos && pos.length !== 0 ? scratch.floats(pos) : 0,
      count: colors.length,
      matrix: localMatrix
        ? scratch.floats(JsiSkMatrix.fromValue(localMatrix))
        : 0,
    };
  }

  private shader(pointer: number) {
    return new JsiSkShader(this.ctx, pointer);
  }

  MakeLinearGradient(
    start: SkPoint,
    end: SkPoint,
    colors: SkColor[],
    pos: number[] | null,
    mode: TileMode,
    localMatrix?: SkMatrix,
    flags?: number
  ) {
    const s = this.stops(colors, pos, localMatrix);
    return this.shader(
      this.m._sk_shader_linear_gradient_rn(
        start.x,
        start.y,
        end.x,
        end.y,
        s.colors,
        s.positions,
        s.count,
        mode,
        s.matrix,
        flags ?? 0
      )
    );
  }

  MakeRadialGradient(
    center: SkPoint,
    radius: number,
    colors: SkColor[],
    pos: number[] | null,
    mode: TileMode,
    localMatrix?: SkMatrix,
    flags?: number
  ) {
    const s = this.stops(colors, pos, localMatrix);
    return this.shader(
      this.m._sk_shader_radial_gradient_rn(
        center.x,
        center.y,
        radius,
        s.colors,
        s.positions,
        s.count,
        mode,
        s.matrix,
        flags ?? 0
      )
    );
  }

  MakeTwoPointConicalGradient(
    start: SkPoint,
    startRadius: number,
    end: SkPoint,
    endRadius: number,
    colors: SkColor[],
    pos: number[] | null,
    mode: TileMode,
    localMatrix?: SkMatrix,
    flags?: number
  ) {
    const s = this.stops(colors, pos, localMatrix);
    return this.shader(
      this.m._sk_shader_conical_gradient_rn(
        start.x,
        start.y,
        startRadius,
        end.x,
        end.y,
        endRadius,
        s.colors,
        s.positions,
        s.count,
        mode,
        s.matrix,
        flags ?? 0
      )
    );
  }

  MakeSweepGradient(
    cx: number,
    cy: number,
    colors: SkColor[],
    pos: number[] | null,
    mode: TileMode,
    localMatrix?: SkMatrix | null,
    flags?: number,
    startAngleInDegrees?: number,
    endAngleInDegrees?: number
  ) {
    const s = this.stops(colors, pos, localMatrix);
    return this.shader(
      this.m._sk_shader_sweep_gradient_rn(
        cx,
        cy,
        startAngleInDegrees ?? 0,
        endAngleInDegrees ?? 360,
        s.colors,
        s.positions,
        s.count,
        mode,
        s.matrix,
        flags ?? 0
      )
    );
  }

  MakeTurbulence(
    baseFreqX: number,
    baseFreqY: number,
    octaves: number,
    seed: number,
    tileW: number,
    tileH: number
  ) {
    return this.shader(
      this.m._sk_shader_noise(
        1,
        baseFreqX,
        baseFreqY,
        octaves,
        seed,
        tileW,
        tileH
      )
    );
  }

  MakeFractalNoise(
    baseFreqX: number,
    baseFreqY: number,
    octaves: number,
    seed: number,
    tileW: number,
    tileH: number
  ) {
    return this.shader(
      this.m._sk_shader_noise(
        0,
        baseFreqX,
        baseFreqY,
        octaves,
        seed,
        tileW,
        tileH
      )
    );
  }

  MakeBlend(mode: BlendMode, one: SkShader, two: SkShader) {
    return this.shader(
      this.m._sk_shader_blend(
        toBlendMode(mode),
        HostObject.fromValue(one),
        HostObject.fromValue(two)
      )
    );
  }

  MakeColor(color: SkColor) {
    return this.shader(
      this.m._sk_shader_color(color[0], color[1], color[2], color[3])
    );
  }
}

import type {
  StrokeJoin,
  BlendMode,
  SkColor,
  SkColorFilter,
  SkImageFilter,
  SkPaint,
  SkShader,
  StrokeCap,
  PaintStyle,
  SkMaskFilter,
  SkPathEffect,
} from "../types";

import type { WebContext } from "./Host";
import { HostObject } from "./Host";

export class JsiSkPaint extends HostObject<"Paint"> implements SkPaint {
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "Paint", (p) => ctx.module._sk_paint_delete(p));
  }

  static make(ctx: WebContext) {
    return new JsiSkPaint(ctx, ctx.module._sk_paint_new());
  }

  private get m() {
    return this.ctx.module;
  }

  private get p() {
    return HostObject.fromValue(this);
  }

  copy() {
    return new JsiSkPaint(this.ctx, this.m._sk_paint_copy(this.p));
  }

  assign(paint: SkPaint) {
    this.m._sk_paint_assign(this.p, HostObject.fromValue(paint));
  }

  reset() {
    this.m._sk_paint_reset(this.p);
  }

  getAlphaf() {
    return this.getColor()[3];
  }

  getColor() {
    const at = this.m._sk_paint_color(this.p) >> 2;
    return this.m.HEAPF32.slice(at, at + 4);
  }

  getStrokeCap() {
    return this.m._sk_paint_stroke_cap(this.p);
  }

  getStrokeJoin() {
    return this.m._sk_paint_stroke_join(this.p);
  }

  getStrokeMiter() {
    return this.m._sk_paint_stroke_miter(this.p);
  }

  getStrokeWidth() {
    return this.m._sk_paint_stroke_width(this.p);
  }

  setAlphaf(alpha: number) {
    this.m._sk_paint_set_alpha(this.p, alpha);
  }

  setAntiAlias(aa: boolean) {
    this.m._sk_paint_set_anti_alias(this.p, aa ? 1 : 0);
  }

  setDither(dither: boolean) {
    this.m._sk_paint_set_dither(this.p, dither ? 1 : 0);
  }

  setBlendMode(blendMode: BlendMode) {
    this.m._sk_paint_set_blend_mode_rn(this.p, blendMode);
  }

  setColor(color: SkColor) {
    this.m._sk_paint_set_color(this.p, color[0], color[1], color[2], color[3]);
  }

  setColorFilter(filter: SkColorFilter | null) {
    this.m._sk_paint_set_color_filter(
      this.p,
      HostObject.fromValueOrNull(filter)
    );
  }

  setImageFilter(filter: SkImageFilter | null) {
    this.m._sk_paint_set_image_filter(
      this.p,
      HostObject.fromValueOrNull(filter)
    );
  }

  setMaskFilter(filter: SkMaskFilter | null) {
    this.m._sk_paint_set_mask_filter(
      this.p,
      HostObject.fromValueOrNull(filter)
    );
  }

  setPathEffect(effect: SkPathEffect | null) {
    this.m._sk_paint_set_path_effect(
      this.p,
      HostObject.fromValueOrNull(effect)
    );
  }

  setShader(shader: SkShader | null) {
    this.m._sk_paint_set_shader(this.p, HostObject.fromValueOrNull(shader));
  }

  setStrokeCap(cap: StrokeCap) {
    this.m._sk_paint_set_stroke_cap(this.p, cap);
  }

  setStrokeJoin(join: StrokeJoin) {
    this.m._sk_paint_set_stroke_join(this.p, join);
  }

  setStrokeMiter(limit: number) {
    this.m._sk_paint_set_stroke_miter(this.p, limit);
  }

  setStrokeWidth(width: number) {
    this.m._sk_paint_set_stroke_width(this.p, width);
  }

  setStyle(style: PaintStyle) {
    this.m._sk_paint_set_style(this.p, style);
  }
}

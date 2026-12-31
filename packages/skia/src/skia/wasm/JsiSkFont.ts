import type {
  FontEdging,
  FontHinting,
  FontMetrics,
  SkFont,
  SkPaint,
  SkPoint,
  SkRect,
  SkTypeface,
} from "../types";

import type { WebContext } from "./Host";
import { HostObject } from "./Host";
import { JsiSkRect } from "./JsiSkRect";
import { JsiSkTypeface, glyphIDs } from "./JsiSkTypeface";

export class JsiSkFont extends HostObject<"Font"> implements SkFont {
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "Font", (p) => ctx.module._sk_font_delete(p));
  }

  // As SkFont(typeface, size) on native: no subpixel positioning.
  static make(ctx: WebContext, typeface?: SkTypeface, size?: number) {
    const pointer = ctx.module._sk_font_new(
      HostObject.fromValueOrNull(typeface),
      size ?? 12
    );
    ctx.module._sk_font_set_subpixel(pointer, 0);
    return new JsiSkFont(ctx, pointer);
  }

  private get m() {
    return this.ctx.module;
  }

  private get f() {
    return HostObject.fromValue(this);
  }

  measureText(text: string, paint?: SkPaint): SkRect {
    const { scratch } = this.ctx;
    scratch.reset();
    const pointer = scratch.text(text);
    const at =
      this.m._sk_font_measure_text(
        this.f,
        pointer,
        scratch.length,
        HostObject.fromValueOrNull(paint)
      ) >> 2;
    const r = this.m.HEAPF32;
    return new JsiSkRect(this.ctx, r[at + 1], r[at + 2], r[at + 3], r[at + 4]);
  }

  getTextWidth(text: string, paint?: SkPaint) {
    return this.getGlyphWidths(this.getGlyphIDs(text), paint).reduce(
      (a, b) => a + b,
      0
    );
  }

  getMetrics(): FontMetrics {
    const at = this.m._sk_font_metrics_rn(this.f) >> 2;
    const r = this.m.HEAPF32;
    const metrics: FontMetrics = {
      ascent: r[at],
      descent: r[at + 1],
      leading: r[at + 2],
    };
    if (r[at + 3] !== 0) {
      metrics.bounds = JsiSkRect.fromLTRB(
        this.ctx,
        r[at + 4],
        r[at + 5],
        r[at + 6],
        r[at + 7]
      );
    }
    return metrics;
  }

  getGlyphIDs(str: string, numCodePoints?: number) {
    const { scratch } = this.ctx;
    scratch.reset();
    const text = scratch.text(str);
    const { length } = scratch;
    // How many glyphs the text has, then the glyphs.
    const count = this.m._sk_font_glyphs(this.f, text, length, 0, 0);
    const glyphs = scratch.alloc(count * 2);
    this.m._sk_font_glyphs(this.f, text, length, glyphs, count);
    return glyphIDs(this.m.HEAPU8.buffer, glyphs, count, numCodePoints);
  }

  getGlyphWidths(glyphs: number[], paint?: SkPaint | null) {
    const { scratch } = this.ctx;
    scratch.reset();
    const count = glyphs.length;
    const ids = scratch.uint16s(glyphs);
    const widths = scratch.alloc(count * 4);
    this.m._sk_font_glyph_widths_paint(
      this.f,
      ids,
      count,
      HostObject.fromValueOrNull(paint),
      widths
    );
    return Array.from(
      this.m.HEAPF32.subarray(widths >> 2, (widths >> 2) + count)
    );
  }

  getGlyphIntercepts(
    glyphs: number[],
    positions: SkPoint[],
    top: number,
    bottom: number
  ) {
    if (glyphs.length > positions.length) {
      throw new Error("Not enough x,y position pairs for glyphs");
    }
    const { scratch } = this.ctx;
    scratch.reset();
    const count = glyphs.length;
    const ids = scratch.uint16s(glyphs);
    const points = scratch.floats(
      positions.slice(0, count).flatMap((p) => [p.x, p.y])
    );
    const at =
      this.m._sk_font_intercepts(this.f, ids, points, count, top, bottom) >> 2;
    const heap = this.m.HEAPF32;
    return Array.from(heap.subarray(at + 1, at + 1 + heap[at]));
  }

  getScaleX() {
    return this.m._sk_font_scale_x(this.f);
  }

  getSize() {
    return this.m._sk_font_size(this.f);
  }

  getSkewX() {
    return this.m._sk_font_skew_x(this.f);
  }

  isEmbolden() {
    return this.m._sk_font_is_embolden(this.f) !== 0;
  }

  getTypeface() {
    const typeface = this.m._sk_font_ref_typeface(this.f);
    return typeface === 0 ? null : new JsiSkTypeface(this.ctx, typeface);
  }

  setEdging(edging: FontEdging) {
    this.m._sk_font_set_edging(this.f, edging);
  }

  setEmbeddedBitmaps(embeddedBitmaps: boolean) {
    this.m._sk_font_set_embedded_bitmaps(this.f, embeddedBitmaps ? 1 : 0);
  }

  setHinting(hinting: FontHinting) {
    this.m._sk_font_set_hinting(this.f, hinting);
  }

  setLinearMetrics(linearMetrics: boolean) {
    this.m._sk_font_set_linear_metrics(this.f, linearMetrics ? 1 : 0);
  }

  setScaleX(sx: number) {
    this.m._sk_font_set_scale_x(this.f, sx);
  }

  setSize(points: number) {
    this.m._sk_font_set_size(this.f, points);
  }

  setSkewX(sx: number) {
    this.m._sk_font_set_skew_x(this.f, sx);
  }

  setEmbolden(embolden: boolean) {
    this.m._sk_font_set_embolden(this.f, embolden ? 1 : 0);
  }

  setSubpixel(subpixel: boolean) {
    this.m._sk_font_set_subpixel(this.f, subpixel ? 1 : 0);
  }

  setTypeface(face: SkTypeface | null) {
    this.m._sk_font_set_typeface(this.f, HostObject.fromValueOrNull(face));
  }
}

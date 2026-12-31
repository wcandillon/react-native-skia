import type {
  BlendMode,
  ClipOp,
  FilterMode,
  MipmapMode,
  PointMode,
  ImageInfo,
  SkCanvas,
  SkColor,
  SkFont,
  SkImage,
  SkImageFilter,
  SkMatrix,
  SkPaint,
  SkPath,
  SkPicture,
  SkPoint,
  SkRect,
  InputRRect,
  SkSVG,
  SkTextBlob,
  SkShapeBlob,
  SkVertices,
  SkRSXform,
  CubicResampler,
  FilterOptions,
} from "../types";
import { SaveLayerFlag, isCubicSampling } from "../types";
import { SkiaValidationError } from "../types/Errors";

import type { Host, WebContext } from "./Host";
import { HostObject, throwNotAvailableOnWeb } from "./Host";
import type { Sampling } from "./JsiSkImage";
import {
  readImagePixels,
  readbackPixels,
  validateReadInfo,
} from "./JsiSkImage";
import { JsiSkImageFilter } from "./JsiSkImageFilter";
import { JsiSkMatrix } from "./JsiSkMatrix";
import { JsiSkRect } from "./JsiSkRect";
import { JsiSkRRect } from "./JsiSkRRect";
import { JsiSkRSXform } from "./JsiSkRSXform";
import type { JsiSkShapeBlob } from "./JsiSkShapeBlob";
import type { JsiSkTextBlob } from "./JsiSkTextBlob";

/**
 * A canvas that the wrapper borrows: from a surface, a picture recorder or a
 * frame of a view. It is valid as long as what it comes from is.
 */
export class JsiSkCanvas extends HostObject<"Canvas"> implements SkCanvas {
  private detached = false;

  /**
   * `owner` is the wrapper of what the canvas comes from. The canvas keeps it
   * alive: if it were collected, the canvas would draw through a dangling
   * pointer.
   */
  constructor(
    ctx: WebContext,
    pointer: number,
    protected owner: Host | null
  ) {
    super(ctx, pointer, "Canvas", null);
    // Out of an enumeration of the properties, as the context is (see Host).
    Object.defineProperty(this, "owner", { enumerable: false });
  }

  /**
   * What it comes from is gone (a disposed surface, a finished recording):
   * drawing throws instead of drawing through a dangling pointer.
   */
  detach() {
    this.detached = true;
    this.pointer = 0;
    this.owner = null;
  }

  protected get m() {
    return this.ctx.module;
  }

  protected get c() {
    if (this.detached) {
      throw new Error(
        "Attempted to use a canvas whose surface was disposed or whose recording has finished."
      );
    }
    return HostObject.fromValue(this);
  }

  // ---- State.

  save() {
    return this.m._sk_canvas_save(this.c);
  }

  saveLayer(
    paint?: SkPaint,
    bounds?: SkRect | null,
    backdrop?: SkImageFilter | null,
    flags: SaveLayerFlag | 0 = 0
  ): number {
    // sk_canvas_save_layer takes no flags.
    if ((flags & SaveLayerFlag.SaveLayerF16ColorType) !== 0) {
      throwNotAvailableOnWeb("SaveLayerFlag.SaveLayerF16ColorType");
    }
    if ((flags & SaveLayerFlag.SaveLayerInitWithPrevious) !== 0 && !backdrop) {
      return this.saveLayerWithPrevious(paint, bounds);
    }
    const { scratch } = this.ctx;
    scratch.reset();
    // sk_canvas_save_layer takes x, y, width and height.
    const rect = bounds
      ? scratch.floats([bounds.x, bounds.y, bounds.width, bounds.height])
      : 0;
    return this.m._sk_canvas_save_layer(
      this.c,
      HostObject.fromValueOrNull(paint),
      rect,
      HostObject.fromValueOrNull(backdrop)
    );
  }

  // A layer that starts with what is behind it is a layer with a backdrop
  // filter that changes nothing.
  private saveLayerWithPrevious(paint?: SkPaint, bounds?: SkRect | null) {
    const identity = new JsiSkImageFilter(
      this.ctx,
      this.m._sk_image_filter_offset_rn(0, 0, 0, 0)
    );
    try {
      return this.saveLayer(paint, bounds, identity);
    } finally {
      identity.dispose();
    }
  }

  restore() {
    this.m._sk_canvas_restore(this.c);
  }

  restoreToCount(saveCount: number) {
    this.m._sk_canvas_restore_to_count(this.c, saveCount);
  }

  getSaveCount() {
    return this.m._sk_canvas_save_count(this.c);
  }

  getTotalMatrix(): SkMatrix {
    const at = this.m._sk_canvas_matrix(this.c) >> 2;
    return new JsiSkMatrix(this.ctx, this.m.HEAPF32.slice(at, at + 9));
  }

  rotate(rotationInDegrees: number, rx: number, ry: number) {
    this.m._sk_canvas_rotate(
      this.c,
      (rotationInDegrees * Math.PI) / 180,
      rx,
      ry
    );
  }

  scale(sx: number, sy: number) {
    this.m._sk_canvas_scale(this.c, sx, sy);
  }

  skew(sx: number, sy: number) {
    this.m._sk_canvas_skew(this.c, sx, sy);
  }

  translate(dx: number, dy: number) {
    this.m._sk_canvas_translate(this.c, dx, dy);
  }

  concat(m: SkMatrix | number[]) {
    const v = JsiSkMatrix.fromValue(m);
    this.m._sk_canvas_concat(
      this.c,
      v[0],
      v[1],
      v[2],
      v[3],
      v[4],
      v[5],
      v[6],
      v[7],
      v[8]
    );
  }

  // ---- Clips.

  clipPath(path: SkPath, op: ClipOp, doAntiAlias: boolean) {
    this.m._sk_canvas_clip_path(
      this.c,
      HostObject.fromValue(path),
      op,
      doAntiAlias ? 1 : 0
    );
  }

  clipRect(rect: SkRect, op: ClipOp, doAntiAlias: boolean) {
    this.m._sk_canvas_clip_rect(
      this.c,
      rect.x,
      rect.y,
      rect.width,
      rect.height,
      op,
      doAntiAlias ? 1 : 0
    );
  }

  clipRRect(rrect: InputRRect, op: ClipOp, doAntiAlias: boolean) {
    const { scratch } = this.ctx;
    scratch.reset();
    const r = JsiSkRRect.fromValue(rrect);
    this.m._sk_canvas_clip_rounded_rect(
      this.c,
      r[0],
      r[1],
      r[2] - r[0],
      r[3] - r[1],
      scratch.floats(r.subarray(4)),
      op,
      doAntiAlias ? 1 : 0
    );
  }

  // ---- Drawing.

  drawColor(color: SkColor, blendMode?: BlendMode) {
    // SrcOver by default, as SkCanvas::drawColor.
    this.m._sk_canvas_draw_color(
      this.c,
      color[0],
      color[1],
      color[2],
      color[3],
      blendMode ?? 3
    );
  }

  clear(color: SkColor) {
    this.m._sk_canvas_clear(this.c, color[0], color[1], color[2], color[3]);
  }

  drawPaint(paint: SkPaint) {
    this.m._sk_canvas_draw_paint(this.c, HostObject.fromValue(paint));
  }

  drawRect(rect: SkRect, paint: SkPaint) {
    this.m._sk_canvas_draw_rect(
      this.c,
      rect.x,
      rect.y,
      rect.width,
      rect.height,
      HostObject.fromValue(paint)
    );
  }

  drawLine(x0: number, y0: number, x1: number, y1: number, paint: SkPaint) {
    this.m._sk_canvas_draw_line(
      this.c,
      x0,
      y0,
      x1,
      y1,
      HostObject.fromValue(paint)
    );
  }

  drawCircle(cx: number, cy: number, radius: number, paint: SkPaint) {
    this.m._sk_canvas_draw_circle(
      this.c,
      cx,
      cy,
      radius,
      HostObject.fromValue(paint)
    );
  }

  drawOval(oval: SkRect, paint: SkPaint) {
    this.m._sk_canvas_draw_oval(
      this.c,
      oval.x,
      oval.y,
      oval.width,
      oval.height,
      HostObject.fromValue(paint)
    );
  }

  drawArc(
    oval: SkRect,
    startAngle: number,
    sweepAngle: number,
    useCenter: boolean,
    paint: SkPaint
  ) {
    this.m._sk_canvas_draw_arc(
      this.c,
      oval.x,
      oval.y,
      oval.width,
      oval.height,
      (startAngle * Math.PI) / 180,
      (sweepAngle * Math.PI) / 180,
      useCenter ? 1 : 0,
      HostObject.fromValue(paint)
    );
  }

  drawRRect(rrect: InputRRect, paint: SkPaint) {
    const { scratch } = this.ctx;
    scratch.reset();
    const r = JsiSkRRect.fromValue(rrect);
    this.m._sk_canvas_draw_rounded_rect_corners(
      this.c,
      r[0],
      r[1],
      r[2] - r[0],
      r[3] - r[1],
      scratch.floats(r.subarray(4)),
      HostObject.fromValue(paint)
    );
  }

  drawPoints(mode: PointMode, points: SkPoint[], paint: SkPaint) {
    const { scratch } = this.ctx;
    scratch.reset();
    const xy = new Float32Array(points.length * 2);
    points.forEach((point, i) => {
      xy[2 * i] = point.x;
      xy[2 * i + 1] = point.y;
    });
    this.m._sk_canvas_draw_points(
      this.c,
      mode,
      scratch.floats(xy),
      points.length,
      HostObject.fromValue(paint)
    );
  }

  drawPath(path: SkPath, paint: SkPaint) {
    this.m._sk_canvas_draw_path(
      this.c,
      HostObject.fromValue(path),
      HostObject.fromValue(paint)
    );
  }

  drawPicture(skp: SkPicture) {
    this.m._sk_canvas_draw_picture(this.c, HostObject.fromValue(skp), 0);
  }

  drawDRRect(outer: InputRRect, inner: InputRRect, paint: SkPaint) {
    const { scratch } = this.ctx;
    scratch.reset();
    this.m._sk_canvas_draw_drrect(
      this.c,
      scratch.floats(JsiSkRRect.fromValue(outer)),
      scratch.floats(JsiSkRRect.fromValue(inner)),
      HostObject.fromValue(paint)
    );
  }

  // ---- Images. Without sampling options, the default of SkCanvas: nearest.

  private image(
    img: SkImage,
    x: number,
    y: number,
    sampling: Sampling,
    paint?: SkPaint | null
  ) {
    this.m._sk_canvas_draw_image_sampled(
      this.c,
      HostObject.fromValue(img),
      x,
      y,
      ...sampling,
      HostObject.fromValueOrNull(paint)
    );
  }

  private imageRect(
    img: SkImage,
    src: SkRect,
    dest: SkRect,
    sampling: Sampling,
    paint: SkPaint | null | undefined,
    fast: boolean
  ) {
    const { scratch } = this.ctx;
    scratch.reset();
    this.m._sk_canvas_draw_image_rect_sampled(
      this.c,
      HostObject.fromValue(img),
      scratch.floats(JsiSkRect.fromValue(src)),
      scratch.floats(JsiSkRect.fromValue(dest)),
      ...sampling,
      fast ? 1 : 0,
      HostObject.fromValueOrNull(paint)
    );
  }

  drawImage(image: SkImage, x: number, y: number, paint?: SkPaint | null) {
    this.image(image, x, y, [0, 0, 0, 0], paint);
  }

  drawImageRect(
    img: SkImage,
    src: SkRect,
    dest: SkRect,
    paint: SkPaint,
    fastSample?: boolean
  ) {
    this.imageRect(img, src, dest, [0, 0, 0, 0], paint, fastSample === true);
  }

  drawImageCubic(
    img: SkImage,
    left: number,
    top: number,
    B: number,
    C: number,
    paint?: SkPaint | null
  ) {
    this.image(img, left, top, [-1, 0, B, C], paint);
  }

  drawImageOptions(
    img: SkImage,
    left: number,
    top: number,
    fm: FilterMode,
    mm: MipmapMode,
    paint?: SkPaint | null
  ) {
    this.image(img, left, top, [fm, mm, 0, 0], paint);
  }

  drawImageNine(
    img: SkImage,
    center: SkRect,
    dest: SkRect,
    filter: FilterMode,
    paint?: SkPaint | null
  ) {
    const { scratch } = this.ctx;
    scratch.reset();
    // The center is rounded to integers, as on native (SkRect::round).
    const r = JsiSkRect.fromValue(center);
    this.m._sk_canvas_draw_image_nine(
      this.c,
      HostObject.fromValue(img),
      scratch.uint32s(Array.from(r, (v) => Math.round(v) >>> 0)),
      scratch.floats(JsiSkRect.fromValue(dest)),
      filter,
      HostObject.fromValueOrNull(paint)
    );
  }

  drawImageRectCubic(
    img: SkImage,
    src: SkRect,
    dest: SkRect,
    B: number,
    C: number,
    paint?: SkPaint | null
  ) {
    this.imageRect(img, src, dest, [-1, 0, B, C], paint, false);
  }

  drawImageRectOptions(
    img: SkImage,
    src: SkRect,
    dest: SkRect,
    fm: FilterMode,
    mm: MipmapMode,
    paint?: SkPaint | null
  ) {
    this.imageRect(img, src, dest, [fm, mm, 0, 0], paint, false);
  }

  // ---- Meshes.

  drawVertices(verts: SkVertices, mode: BlendMode, paint: SkPaint) {
    this.ctx.check(
      this.m._sk_canvas_draw_vertices(
        this.c,
        HostObject.fromValue(verts),
        mode,
        HostObject.fromValue(paint)
      )
    );
  }

  drawPatch(
    cubics: readonly SkPoint[],
    colors?: readonly SkColor[] | null,
    texs?: readonly SkPoint[] | null,
    mode?: BlendMode | null,
    paint?: SkPaint
  ) {
    if (cubics.length !== 12) {
      throw new Error("Cubic points array must contain exactly 12 points");
    }
    if (colors && colors.length !== 4) {
      throw new Error("Colors array must contain exactly 4 colors");
    }
    if (texs && texs.length !== 4) {
      throw new Error(
        "Texture coordinates array must contain exactly 4 points"
      );
    }
    const { scratch } = this.ctx;
    scratch.reset();
    this.ctx.check(
      this.m._sk_canvas_draw_patch(
        this.c,
        scratch.floats(flattenPoints(cubics)),
        colors ? scratch.uint32s(colors.map(colorToInt)) : 0,
        texs ? scratch.floats(flattenPoints(texs)) : 0,
        // Modulate by default, as on native.
        mode ?? 13,
        HostObject.fromValueOrNull(paint)
      )
    );
  }

  drawAtlas(
    atlas: SkImage,
    srcs: SkRect[],
    dsts: SkRSXform[],
    paint: SkPaint,
    blendMode?: BlendMode | null,
    colors?: readonly SkColor[] | null,
    sampling?: CubicResampler | FilterOptions | null
  ) {
    if (srcs.length !== dsts.length) {
      throw new Error("Transforms and rects arrays must have the same length");
    }
    if (colors && colors.length !== srcs.length) {
      throw new Error(
        "Colors array must have the same length as rects/transforms"
      );
    }
    const { scratch } = this.ctx;
    scratch.reset();
    const rects = new Float32Array(srcs.length * 4);
    const xforms = new Float32Array(dsts.length * 4);
    srcs.forEach((rect, i) => rects.set(JsiSkRect.fromValue(rect), i * 4));
    dsts.forEach((xform, i) =>
      xforms.set(JsiSkRSXform.fromValue(xform), i * 4)
    );
    // Linear by default, as on native.
    let options: Sampling = [1, 0, 0, 0];
    if (sampling && isCubicSampling(sampling)) {
      options = [-1, 0, sampling.B, sampling.C];
    } else if (sampling) {
      options = [sampling.filter, sampling.mipmap ?? 0, 0, 0];
    }
    this.ctx.check(
      this.m._sk_canvas_draw_atlas(
        this.c,
        HostObject.fromValue(atlas),
        scratch.floats(rects),
        scratch.floats(xforms),
        colors ? scratch.uint32s(colors.map(colorToInt)) : 0,
        srcs.length,
        // DstOver by default, as on native.
        blendMode ?? 4,
        ...options,
        HostObject.fromValue(paint)
      )
    );
  }

  // ---- Text.

  drawText(str: string, x: number, y: number, paint: SkPaint, font: SkFont) {
    const { scratch } = this.ctx;
    scratch.reset();
    const text = scratch.text(str);
    this.m._sk_canvas_draw_text(
      this.c,
      text,
      scratch.length,
      x,
      y,
      HostObject.fromValue(font),
      HostObject.fromValue(paint)
    );
  }

  drawTextBlob(blob: SkTextBlob, x: number, y: number, paint: SkPaint) {
    if ((blob as JsiSkTextBlob).empty) {
      return;
    }
    this.m._sk_canvas_draw_text_blob(
      this.c,
      HostObject.fromValue(blob),
      x,
      y,
      HostObject.fromValue(paint)
    );
  }

  drawGlyphs(
    glyphs: number[],
    positions: SkPoint[],
    x: number,
    y: number,
    font: SkFont,
    paint: SkPaint
  ) {
    if (glyphs.length !== positions.length) {
      throw new Error("Glyphs and positions arrays must have the same length");
    }
    const { scratch } = this.ctx;
    scratch.reset();
    this.m._sk_canvas_draw_glyphs(
      this.c,
      scratch.uint16s(glyphs),
      scratch.floats(flattenPoints(positions)),
      glyphs.length,
      x,
      y,
      HostObject.fromValue(font),
      HostObject.fromValue(paint)
    );
  }

  drawShapes(blob: SkShapeBlob, paint?: SkPaint | null) {
    (blob as JsiSkShapeBlob).drawOn(this.c, HostObject.fromValueOrNull(paint));
  }

  drawSVG(svg: SkSVG, width?: number, height?: number) {
    // Without both sizes, the SVG takes the size of the canvas, as on native.
    const sized = width !== undefined && height !== undefined;
    this.m._sk_canvas_draw_svg(
      this.c,
      HostObject.fromValue(svg),
      sized ? width : -1,
      sized ? height : -1
    );
  }

  // ---- Pixels.

  /**
   * The pixels of the surface the canvas draws into, read from a snapshot
   * as image.readPixels() reads them. A canvas without a surface (a picture
   * recording) rejects with a SkiaValidationError, as on native.
   */
  async readPixels(srcX: number, srcY: number, imageInfo: ImageInfo) {
    validateReadInfo(imageInfo);
    const { module } = this.ctx;
    const handle = module._sk_canvas_snapshot(this.c);
    if (handle === 0) {
      throw new SkiaValidationError(
        "readPixels: this canvas has no pixels to read (it records a picture), or the rectangle lies outside of it"
      );
    }
    try {
      const pixels = await readImagePixels(this.ctx, handle);
      return readbackPixels(
        pixels,
        Math.trunc(srcX),
        Math.trunc(srcY),
        imageInfo
      );
    } finally {
      module._sk_resource_release(handle);
    }
  }
}

const flattenPoints = (points: readonly SkPoint[]) => {
  const xy = new Float32Array(points.length * 2);
  points.forEach((point, i) => {
    xy[2 * i] = point.x;
    xy[2 * i + 1] = point.y;
  });
  return xy;
};

// SkColor (unpremultiplied ARGB) from a color in [0, 1], truncated like
// SkColorSetARGB(a * 255, ...) on native.
export const colorToInt = (color: SkColor) =>
  ((((color[3] * 255) & 0xff) << 24) |
    (((color[0] * 255) & 0xff) << 16) |
    (((color[1] * 255) & 0xff) << 8) |
    ((color[2] * 255) & 0xff)) >>>
  0;

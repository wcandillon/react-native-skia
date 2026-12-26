import type {
  FillType,
  InputMatrix,
  InputRRect,
  SkMatrix,
  SkPath,
  SkPathBuilder,
  SkPoint,
  SkRect,
} from "../types";

import type { WebContext } from "./Host";
import { HostObject } from "./Host";
import { JsiSkPath, readBounds, readPoint } from "./JsiSkPath";
import { JsiSkMatrix } from "./JsiSkMatrix";
import { JsiSkRect } from "./JsiSkRect";
import { JsiSkRRect } from "./JsiSkRRect";

/** A path builder: a skwasm::PathObject, as a path is. */
export class JsiSkPathBuilder
  extends HostObject<"PathBuilder">
  implements SkPathBuilder
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "PathBuilder", (p) => ctx.module._sk_path_delete(p));
  }

  private get m() {
    return this.ctx.module;
  }

  private get p() {
    return HostObject.fromValue(this);
  }

  /** A rect as four floats in scratch memory. */
  private rect(rect: SkRect) {
    return this.ctx.scratch.floats(JsiSkRect.fromValue(rect));
  }

  moveTo(x: number, y: number) {
    this.m._sk_path_move_to(this.p, x, y);
    return this;
  }

  rMoveTo(x: number, y: number) {
    this.m._sk_path_r_move_to(this.p, x, y);
    return this;
  }

  lineTo(x: number, y: number) {
    this.m._sk_path_line_to(this.p, x, y);
    return this;
  }

  rLineTo(x: number, y: number) {
    this.m._sk_path_r_line_to(this.p, x, y);
    return this;
  }

  quadTo(x1: number, y1: number, x2: number, y2: number) {
    this.m._sk_path_quad_to(this.p, x1, y1, x2, y2);
    return this;
  }

  rQuadTo(x1: number, y1: number, x2: number, y2: number) {
    this.m._sk_path_r_quad_to(this.p, x1, y1, x2, y2);
    return this;
  }

  conicTo(x1: number, y1: number, x2: number, y2: number, w: number) {
    this.m._sk_path_conic_to(this.p, x1, y1, x2, y2, w);
    return this;
  }

  rConicTo(x1: number, y1: number, x2: number, y2: number, w: number) {
    this.m._sk_path_r_conic_to(this.p, x1, y1, x2, y2, w);
    return this;
  }

  cubicTo(
    x1: number,
    y1: number,
    x2: number,
    y2: number,
    x3: number,
    y3: number
  ) {
    this.m._sk_path_cubic_to(this.p, x1, y1, x2, y2, x3, y3);
    return this;
  }

  rCubicTo(
    x1: number,
    y1: number,
    x2: number,
    y2: number,
    x3: number,
    y3: number
  ) {
    this.m._sk_path_r_cubic_to(this.p, x1, y1, x2, y2, x3, y3);
    return this;
  }

  close() {
    this.m._sk_path_close(this.p);
    return this;
  }

  arcToOval(
    oval: SkRect,
    startAngleInDegrees: number,
    sweepAngleInDegrees: number,
    forceMoveTo: boolean
  ) {
    this.ctx.scratch.reset();
    this.m._sk_path_arc_to_oval(
      this.p,
      this.rect(oval),
      startAngleInDegrees,
      sweepAngleInDegrees,
      forceMoveTo ? 1 : 0
    );
    return this;
  }

  arcToRotated(
    rx: number,
    ry: number,
    xAxisRotateInDegrees: number,
    useSmallArc: boolean,
    isCCW: boolean,
    x: number,
    y: number
  ) {
    this.m._sk_path_arc_to_rotated(
      this.p,
      rx,
      ry,
      xAxisRotateInDegrees,
      useSmallArc ? 1 : 0,
      isCCW ? 1 : 0,
      x,
      y
    );
    return this;
  }

  rArcTo(
    rx: number,
    ry: number,
    xAxisRotateInDegrees: number,
    useSmallArc: boolean,
    isCCW: boolean,
    dx: number,
    dy: number
  ) {
    this.m._sk_path_r_arc_to(
      this.p,
      rx,
      ry,
      xAxisRotateInDegrees,
      useSmallArc ? 1 : 0,
      isCCW ? 1 : 0,
      dx,
      dy
    );
    return this;
  }

  arcToTangent(x1: number, y1: number, x2: number, y2: number, radius: number) {
    this.m._sk_path_arc_to(this.p, x1, y1, x2, y2, radius);
    return this;
  }

  addRect(rect: SkRect, isCCW?: boolean) {
    this.ctx.scratch.reset();
    this.m._sk_path_add_rect_rn(this.p, this.rect(rect), isCCW ? 1 : 0);
    return this;
  }

  addOval(oval: SkRect, isCCW?: boolean, startIndex?: number) {
    this.ctx.scratch.reset();
    this.m._sk_path_add_oval_rn(
      this.p,
      this.rect(oval),
      isCCW ? 1 : 0,
      startIndex ?? 0
    );
    return this;
  }

  addArc(
    oval: SkRect,
    startAngleInDegrees: number,
    sweepAngleInDegrees: number
  ) {
    this.ctx.scratch.reset();
    this.m._sk_path_add_arc_rn(
      this.p,
      this.rect(oval),
      startAngleInDegrees,
      sweepAngleInDegrees
    );
    return this;
  }

  addRRect(rrect: InputRRect, isCCW?: boolean) {
    this.ctx.scratch.reset();
    this.m._sk_path_add_rrect_rn(
      this.p,
      this.ctx.scratch.floats(JsiSkRRect.fromValue(rrect)),
      isCCW ? 1 : 0
    );
    return this;
  }

  addCircle(x: number, y: number, r: number, isCCW?: boolean) {
    this.m._sk_path_add_circle_rn(this.p, x, y, r, isCCW ? 1 : 0);
    return this;
  }

  addPoly(points: SkPoint[], close: boolean) {
    this.ctx.scratch.reset();
    const xy = new Float32Array(points.length * 2);
    points.forEach((point, i) => {
      xy[i * 2] = point.x;
      xy[i * 2 + 1] = point.y;
    });
    this.m._sk_path_add_polygon(
      this.p,
      this.ctx.scratch.floats(xy),
      points.length,
      close ? 1 : 0
    );
    return this;
  }

  addPath(src: SkPath, matrix?: SkMatrix, extend = false) {
    this.ctx.scratch.reset();
    this.m._sk_path_add_path_rn(
      this.p,
      HostObject.fromValue(src),
      matrix ? this.ctx.scratch.floats(JsiSkMatrix.fromValue(matrix)) : 0,
      extend ? 1 : 0
    );
    return this;
  }

  setFillType(fill: FillType) {
    this.m._sk_path_set_fill_type(this.p, fill);
    return this;
  }

  setIsVolatile(isVolatile: boolean) {
    this.m._sk_path_set_is_volatile(this.p, isVolatile ? 1 : 0);
    return this;
  }

  reset() {
    this.m._sk_path_reset(this.p);
    return this;
  }

  offset(dx: number, dy: number) {
    this.m._sk_path_offset(this.p, dx, dy);
    return this;
  }

  transform(m: InputMatrix) {
    this.ctx.scratch.reset();
    this.m._sk_path_transform_rn(
      this.p,
      this.ctx.scratch.floats(JsiSkMatrix.fromValue(m))
    );
    return this;
  }

  computeBounds(): SkRect {
    return readBounds(this.ctx, this.m._sk_path_bounds(this.p, 0));
  }

  isEmpty(): boolean {
    return this.m._sk_path_is_empty(this.p) !== 0;
  }

  getLastPt(): { x: number; y: number } {
    return readPoint(this.ctx, this.m._sk_path_last_point(this.p));
  }

  countPoints(): number {
    return this.m._sk_path_count_points(this.p);
  }

  /** A path of what the builder holds; the builder keeps it. */
  build(): SkPath {
    return new JsiSkPath(this.ctx, this.m._sk_path_copy(this.p));
  }

  /** A path of what the builder holds; the builder is then empty. */
  detach(): SkPath {
    return new JsiSkPath(this.ctx, this.m._sk_path_detach(this.p));
  }
}

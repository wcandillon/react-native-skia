import type { SkColor, SkPoint, VertexMode } from "../types";

import type { WebContext } from "./Host";
import { colorToInt } from "./JsiSkCanvas";
import { JsiSkVertices } from "./JsiSkVertices";

const flatten = (points: SkPoint[] | Float32Array) => {
  if (points instanceof Float32Array) {
    return points;
  }
  const xy = new Float32Array(points.length * 2);
  points.forEach((point, i) => {
    xy[2 * i] = point.x;
    xy[2 * i + 1] = point.y;
  });
  return xy;
};

/** Skia.MakeVertices, with the checks of native. */
export const MakeVertices = (
  ctx: WebContext,
  mode: VertexMode,
  positions: SkPoint[] | Float32Array,
  textureCoordinates?: SkPoint[] | Float32Array | null,
  colors?: SkColor[],
  indices?: number[] | null,
  _isVolatile?: boolean
) => {
  const { scratch, module } = ctx;
  scratch.reset();
  const xy = flatten(positions);
  const count = xy.length >> 1;
  let texs = 0;
  // An empty array is none, as CanvasKit had it.
  if (textureCoordinates && textureCoordinates.length > 0) {
    const uv = flatten(textureCoordinates);
    if (uv.length >> 1 !== count) {
      throw new Error(
        "The number of texture coordinates must match the number of positions"
      );
    }
    texs = scratch.floats(uv);
  }
  let argb = 0;
  if (colors && colors.length > 0) {
    if (colors.length !== count) {
      throw new Error(
        "The number of colors must match the number of positions"
      );
    }
    argb = scratch.uint32s(colors.map(colorToInt));
  }
  const pointer = module._sk_vertices_new(
    mode,
    count,
    scratch.floats(xy),
    texs,
    argb,
    indices ? indices.length : 0,
    indices ? scratch.uint16s(indices) : 0
  );
  return new JsiSkVertices(ctx, ctx.check(pointer));
};

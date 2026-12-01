import { toMatrix3 } from "../types";
import type { SkMatrix, InputMatrix, Matrix4 } from "../types";

import type { WebContext } from "./Host";
import { BaseHostObject } from "./Host";

/** Row-major 3x3 matrices, as nine numbers. */
const multiply = (a: ArrayLike<number>, b: ArrayLike<number>) => {
  const result = new Float32Array(9);
  for (let r = 0; r < 3; r++) {
    for (let c = 0; c < 3; c++) {
      result[r * 3 + c] =
        a[r * 3] * b[c] + a[r * 3 + 1] * b[3 + c] + a[r * 3 + 2] * b[6 + c];
    }
  }
  return result;
};

const identity = () => Float32Array.of(1, 0, 0, 0, 1, 0, 0, 0, 1);
const translated = (x: number, y: number) =>
  Float32Array.of(1, 0, x, 0, 1, y, 0, 0, 1);
const scaled = (x: number, y: number) =>
  Float32Array.of(x, 0, 0, 0, y, 0, 0, 0, 1);
const skewed = (x: number, y: number) =>
  Float32Array.of(1, x, 0, y, 1, 0, 0, 0, 1);
const rotated = (radians: number) => {
  const s = Math.sin(radians);
  const c = Math.cos(radians);
  return Float32Array.of(c, -s, 0, s, c, 0, 0, 0, 1);
};

const isMatrixHostObject = (obj: InputMatrix): obj is SkMatrix =>
  !Array.isArray(obj) && !(obj instanceof Float32Array);

/**
 * A matrix lives in JS: nine numbers, row-major. Calls into wasm take them
 * as nine floats (Scratch.matrix).
 */
export class JsiSkMatrix extends BaseHostObject<"Matrix"> implements SkMatrix {
  readonly ref: Float32Array;

  constructor(ctx: WebContext, ref?: ArrayLike<number>) {
    super(ctx, "Matrix");
    this.ref = ref ? Float32Array.from(ref) : identity();
  }

  /** The nine numbers of a matrix of any input form. */
  static fromValue(matrix: InputMatrix): ArrayLike<number> {
    if (matrix instanceof JsiSkMatrix) {
      return matrix.ref;
    }
    if (isMatrixHostObject(matrix)) {
      return matrix.get();
    }
    return matrix.length === 16
      ? toMatrix3(matrix as Matrix4)
      : (matrix as ArrayLike<number>);
  }

  private preMultiply(matrix: ArrayLike<number>) {
    this.ref.set(multiply(this.ref, matrix));
  }

  private postMultiply(matrix: ArrayLike<number>) {
    this.ref.set(multiply(matrix, this.ref));
  }

  concat(matrix: InputMatrix) {
    this.preMultiply(JsiSkMatrix.fromValue(matrix));
    return this;
  }

  translate(x: number, y: number) {
    this.preMultiply(translated(x, y));
    return this;
  }

  postTranslate(x: number, y: number) {
    this.postMultiply(translated(x, y));
    return this;
  }

  scale(x: number, y?: number) {
    this.preMultiply(scaled(x, y ?? x));
    return this;
  }

  postScale(x: number, y?: number) {
    this.postMultiply(scaled(x, y ?? x));
    return this;
  }

  skew(x: number, y: number) {
    this.preMultiply(skewed(x, y));
    return this;
  }

  postSkew(x: number, y: number) {
    this.postMultiply(skewed(x, y));
    return this;
  }

  rotate(value: number) {
    this.preMultiply(rotated(value));
    return this;
  }

  postRotate(value: number) {
    this.postMultiply(rotated(value));
    return this;
  }

  identity() {
    this.ref.set(identity());
    return this;
  }

  get() {
    return Array.from(this.ref);
  }
}

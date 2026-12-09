import type { SkRSXform } from "../types";

import type { WebContext } from "./Host";
import { BaseHostObject } from "./Host";

export class JsiSkRSXform
  extends BaseHostObject<"RSXform">
  implements SkRSXform
{
  readonly ref: Float32Array;

  /** scos, ssin, tx and ty, for a call into wasm. */
  static fromValue(rsxform: SkRSXform) {
    if (rsxform instanceof JsiSkRSXform) {
      return rsxform.ref;
    }
    return Float32Array.of(rsxform.scos, rsxform.ssin, rsxform.tx, rsxform.ty);
  }

  constructor(
    ctx: WebContext,
    scos: number,
    ssin: number,
    tx: number,
    ty: number
  ) {
    super(ctx, "RSXform");
    this.ref = Float32Array.of(scos, ssin, tx, ty);
  }

  set(scos: number, ssin: number, tx: number, ty: number) {
    this.ref[0] = scos;
    this.ref[1] = ssin;
    this.ref[2] = tx;
    this.ref[3] = ty;
  }

  get scos() {
    return this.ref[0];
  }

  get ssin() {
    return this.ref[1];
  }

  get tx() {
    return this.ref[2];
  }

  get ty() {
    return this.ref[3];
  }
}

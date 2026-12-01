import type { SkData } from "../types";

import type { WebContext } from "./Host";
import { BaseHostObject } from "./Host";

/** Data lives in JS: its bytes are copied into wasm by what reads them. */
export class JsiSkData extends BaseHostObject<"Data"> implements SkData {
  constructor(
    ctx: WebContext,
    readonly ref: Uint8Array
  ) {
    super(ctx, "Data");
  }

  static fromValue(data: SkData): Uint8Array {
    if (!(data instanceof JsiSkData)) {
      throw new Error("Expected a Data of the web API.");
    }
    return data.ref;
  }
}

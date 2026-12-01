import type { SkData, TypefaceFactory } from "../types";
import { SkiaDecodeError } from "../types/Errors";

import type { WebContext } from "./Host";
import { Host } from "./Host";
import { JsiSkData } from "./JsiSkData";
import { JsiSkTypeface } from "./JsiSkTypeface";

export class JsiSkTypefaceFactory extends Host implements TypefaceFactory {
  constructor(ctx: WebContext) {
    super(ctx);
  }

  MakeFromData(data: SkData) {
    const { module } = this.ctx;
    const bytes = JsiSkData.fromValue(data);
    const pointer = module._malloc(bytes.length);
    module.HEAPU8.set(bytes, pointer);
    const typeface = module._sk_typeface_from_data(pointer, bytes.length);
    module._free(pointer);
    if (typeface === 0) {
      throw new SkiaDecodeError(
        "Typeface.MakeFromData: the data is not a font Skia can read",
        "typeface"
      );
    }
    return new JsiSkTypeface(this.ctx, typeface);
  }
}

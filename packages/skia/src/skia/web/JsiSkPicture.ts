import type {
  FilterMode,
  SkRect,
  TileMode,
  SkPicture,
  SkMatrix,
} from "../types";
import { SkiaInternalError } from "../types/Errors";

import type { WebContext } from "./Host";
import { RefHostObject, HostObject } from "./Host";
import { JsiSkMatrix } from "./JsiSkMatrix";
import { JsiSkShader } from "./JsiSkShader";

export class JsiSkPicture
  extends RefHostObject<"Picture">
  implements SkPicture
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "Picture");
  }

  makeShader(
    tmx: TileMode,
    tmy: TileMode,
    mode: FilterMode,
    localMatrix?: SkMatrix,
    tileRect?: SkRect
  ) {
    const { scratch, module } = this.ctx;
    scratch.reset();
    const matrix = localMatrix
      ? scratch.floats(JsiSkMatrix.fromValue(localMatrix))
      : 0;
    // sk_picture_make_shader takes x, y, width and height.
    const tile = tileRect
      ? scratch.floats([
          tileRect.x,
          tileRect.y,
          tileRect.width,
          tileRect.height,
        ])
      : 0;
    return new JsiSkShader(
      this.ctx,
      module._sk_picture_make_shader(
        HostObject.fromValue(this),
        tmx,
        tmy,
        mode,
        matrix,
        tile
      )
    );
  }

  /** The picture as bytes, for Skia.Picture.Make(). Images are left out. */
  serialize(): Uint8Array {
    const { module } = this.ctx;
    const data = module._sk_picture_serialize(HostObject.fromValue(this));
    if (data === 0) {
      throw new SkiaInternalError("Picture.serialize: serialization failed");
    }
    const bytes = module._sk_data_bytes(data);
    const copy = module.HEAPU8.slice(bytes, bytes + module._sk_data_size(data));
    module._sk_data_unref(data);
    return copy;
  }
}

import type { PictureFactory, SkData } from "../types";
import { SkiaDecodeError } from "../types/Errors";

import type { WebContext } from "./Host";
import { Host } from "./Host";
import { JsiSkData } from "./JsiSkData";
import { JsiSkPicture } from "./JsiSkPicture";
import { JsiSkPictureRecorder } from "./JsiSkPictureRecorder";

export class JsiSkPictureFactory extends Host implements PictureFactory {
  constructor(ctx: WebContext) {
    super(ctx);
  }

  /**
   * A picture from the bytes of picture.serialize(). Throws a
   * SkiaDecodeError for bytes that are not a serialized picture.
   */
  Make(bytes: Uint8Array | ArrayBuffer | SkData) {
    if (bytes === null || typeof bytes !== "object") {
      throw new TypeError(
        "Picture.Make expects an SkData, a Uint8Array or an ArrayBuffer"
      );
    }
    let data: Uint8Array;
    if (bytes instanceof Uint8Array) {
      data = bytes;
    } else if (bytes instanceof ArrayBuffer) {
      data = new Uint8Array(bytes);
    } else {
      data = JsiSkData.fromValue(bytes);
    }
    const { scratch, module } = this.ctx;
    scratch.reset();
    const at = scratch.alloc(data.byteLength);
    module.HEAPU8.set(data, at);
    const pointer = module._sk_picture_from_data(at, data.byteLength);
    if (pointer === 0) {
      throw new SkiaDecodeError(
        "Picture.Make: the data is not a serialized picture",
        "picture"
      );
    }
    return new JsiSkPicture(this.ctx, pointer);
  }

  /** A picture that draws nothing. */
  MakeEmpty() {
    const recorder = new JsiSkPictureRecorder(this.ctx);
    recorder.beginRecording({ x: 0, y: 0, width: 0, height: 0 });
    const picture = recorder.finishRecordingAsPicture();
    recorder.dispose();
    return picture;
  }
}

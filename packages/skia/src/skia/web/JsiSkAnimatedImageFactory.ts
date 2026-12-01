import type { SkAnimatedImage, SkData } from "../types";
import { SkiaDecodeError } from "../types/Errors";
import type { AnimatedImageFactory } from "../types/AnimatedImage/AnimatedImageFactory";

import {
  canDecodeAnimatedImages,
  canDecodeImages,
  decodeAnimation,
  decodeImage,
} from "./Decode";
import type { WebContext } from "./Host";
import { Host, throwNotAvailableOnWeb } from "./Host";
import { JsiSkAnimatedImage } from "./JsiSkAnimatedImage";
import { JsiSkData } from "./JsiSkData";

/**
 * On the web, animated images decode asynchronously with the browser's
 * decoders: see MakeFromEncodedAsync.
 */
export class JsiSkAnimatedImageFactory
  extends Host
  implements AnimatedImageFactory
{
  constructor(ctx: WebContext) {
    super(ctx);
  }

  MakeFromEncoded(_encoded: SkData): SkAnimatedImage {
    return throwNotAvailableOnWeb(
      "Decoding an animated image synchronously",
      "See Skia.AnimatedImage.MakeFromEncodedAsync."
    );
  }

  /**
   * Decodes every frame beforehand with WebCodecs' ImageDecoder, each into a
   * texture. Where there is no ImageDecoder, the image decodes with
   * createImageBitmap() into an animation of its first frame.
   */
  async MakeFromEncodedAsync(encoded: SkData): Promise<SkAnimatedImage> {
    if (!canDecodeImages()) {
      // Node: what MakeFromEncoded does, with the error of the asynchronous
      // decoders.
      try {
        return this.MakeFromEncoded(encoded);
      } catch (e) {
        throw e instanceof SkiaDecodeError ? decodeError() : e;
      }
    }
    const bytes = JsiSkData.fromValue(encoded);
    if (canDecodeAnimatedImages()) {
      const animation = await decodeAnimation(this.ctx, bytes);
      if (animation === null) {
        throw decodeError();
      }
      return new JsiSkAnimatedImage(this.ctx, animation);
    }
    const texture = await decodeImage(this.ctx, bytes);
    if (texture === null) {
      throw decodeError();
    }
    return new JsiSkAnimatedImage(this.ctx, {
      frames: [{ texture, duration: 0 }],
      repetitionCount: 0,
    });
  }
}

const decodeError = () =>
  new SkiaDecodeError("Could not decode the animated image", "animated-image");

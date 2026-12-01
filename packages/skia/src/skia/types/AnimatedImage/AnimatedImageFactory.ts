import type { SkData } from "../Data";
import type { SkiaDecodeError } from "../Errors";

import type { SkAnimatedImage } from "./AnimatedImage";

export interface AnimatedImageFactory {
  /**
   * Decodes the given bytes into an animated image. Throws a
   * `SkiaDecodeError` when the bytes are not an image format Skia can decode.
   * The passed in bytes will be copied into the WASM heap, so the caller can dispose of them.
   *
   * The returned AnimatedImage will be "pointing to" the first frame, i.e. currentFrameDuration
   * and makeImageAtCurrentFrame will be referring to the first frame.
   * On the web, it is not available: see {@link MakeFromEncodedAsync}.
   * @param encoded
   */
  MakeFromEncoded: (encoded: SkData) => SkAnimatedImage;

  /**
   * Decodes the given bytes off the JS thread, the first frame included, and
   * resolves to the animated image. Rejects with a {@link SkiaDecodeError}
   * (format "animated-image") when the bytes are not an image Skia can
   * decode. On the web, the browser decodes every frame beforehand (with
   * WebCodecs' ImageDecoder, or only the first frame where it is missing).
   * @param encoded - Data object with the bytes of an image file
   */
  MakeFromEncodedAsync: (encoded: SkData) => Promise<SkAnimatedImage>;
}

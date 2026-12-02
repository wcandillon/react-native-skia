import type { CanvasKit } from "canvaskit-wasm";

import type { SkAnimatedImage, SkData } from "../types";
import { SkiaDecodeError } from "../types/Errors";
import type { AnimatedImageFactory } from "../types/AnimatedImage/AnimatedImageFactory";

import { Host } from "./Host";
import { JsiSkData } from "./JsiSkData";
import { JsiSkAnimatedImage } from "./JsiSkAnimatedImage";

export class JsiSkAnimatedImageFactory
  extends Host
  implements AnimatedImageFactory
{
  constructor(CanvasKit: CanvasKit) {
    super(CanvasKit);
  }

  MakeFromEncoded(encoded: SkData) {
    const image = this.CanvasKit.MakeAnimatedImageFromEncoded(
      JsiSkData.fromValue(encoded)
    );
    if (image === null) {
      throw new SkiaDecodeError(
        "AnimatedImage.MakeFromEncoded: the data is not an image format Skia can decode",
        "animated-image"
      );
    }
    return new JsiSkAnimatedImage(this.CanvasKit, image);
  }

  // CanvasKit decodes on the calling thread: the promise is settled with
  // what it decodes, and rejects with the error the native backend uses.
  MakeFromEncodedAsync(encoded: SkData) {
    return new Promise<SkAnimatedImage>((resolve, reject) => {
      const image = this.CanvasKit.MakeAnimatedImageFromEncoded(
        JsiSkData.fromValue(encoded)
      );
      if (image === null) {
        reject(
          new SkiaDecodeError(
            "Could not decode the animated image",
            "animated-image"
          )
        );
      } else {
        resolve(new JsiSkAnimatedImage(this.CanvasKit, image));
      }
    });
  }
}

import type { SkAnimatedImage } from "../types/AnimatedImage";

import type { DecodedAnimation } from "./Decode";
import { imageOf } from "./Decode";
import type { WebContext } from "./Host";
import { BaseHostObject } from "./Host";

// SkAnimatedImage::kFinished
const FINISHED = -1;

/**
 * An animated image whose frames were all decoded beforehand, each in a
 * texture (see Skia.AnimatedImage.MakeFromEncodedAsync), and that plays them
 * as SkAnimatedImage does: from the first frame, as many times as the image
 * repeats.
 */
export class JsiSkAnimatedImage
  extends BaseHostObject<"AnimatedImage">
  implements SkAnimatedImage
{
  private current = 0;
  private repetitions: number;

  constructor(
    ctx: WebContext,
    private readonly animation: DecodedAnimation
  ) {
    super(ctx, "AnimatedImage");
    this.repetitions = animation.repetitionCount;
  }

  decodeNextFrame(): number {
    const { frames } = this.animation;
    if (this.current + 1 < frames.length) {
      this.current++;
    } else if (this.repetitions > 0 && frames.length > 1) {
      this.repetitions--;
      this.current = 0;
    } else {
      return FINISHED;
    }
    return frames[this.current].duration;
  }

  currentFrameDuration(): number {
    return this.animation.frames[this.current].duration;
  }

  getFrameCount(): number {
    return this.animation.frames.length;
  }

  // A new image each time, which the caller disposes: the frame stays.
  getCurrentFrame() {
    return imageOf(this.ctx, this.animation.frames[this.current].texture);
  }
}

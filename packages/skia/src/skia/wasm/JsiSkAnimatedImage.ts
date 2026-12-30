import type { SkAnimatedImage } from "../types/AnimatedImage";

import type { DecodedAnimation, DecodedFrame } from "./Decode";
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
  // The frames that getCurrentFrame() handed out.
  private readonly shown = new Set<DecodedFrame>();
  private disposed = false;

  constructor(
    ctx: WebContext,
    private readonly animation: DecodedAnimation
  ) {
    super(ctx, "AnimatedImage");
    this.repetitions = animation.repetitionCount;
  }

  /**
   * Frees the textures of the frames that were never shown right away. An
   * image, and so a shader or a picture, may still draw one that was: those
   * are left to the garbage collector, as nothing tells when Skia is done
   * with them.
   */
  [Symbol.dispose](): void {
    this.animation.frames.forEach((frame) => {
      if (!this.shown.has(frame)) {
        frame.texture.destroy();
      }
    });
    this.animation.frames = [];
    this.shown.clear();
    this.disposed = true;
  }

  private get frames() {
    if (this.disposed) {
      throw new Error("The AnimatedImage was disposed.");
    }
    return this.animation.frames;
  }

  decodeNextFrame(): number {
    const { frames } = this;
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
    return this.frames[this.current].duration;
  }

  getFrameCount(): number {
    return this.frames.length;
  }

  // A new image each time, which the caller disposes: the frame stays.
  getCurrentFrame() {
    const frame = this.frames[this.current];
    this.shown.add(frame);
    return imageOf(this.ctx, frame.texture);
  }
}

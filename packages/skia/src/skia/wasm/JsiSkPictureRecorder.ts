import type { SkPictureRecorder, SkRect } from "../types";

import type { WebContext } from "./Host";
import { HostObject } from "./Host";
import { JsiSkCanvas } from "./JsiSkCanvas";
import { JsiSkPicture } from "./JsiSkPicture";

export class JsiSkPictureRecorder
  extends HostObject<"PictureRecorder">
  implements SkPictureRecorder
{
  // The canvas of the current recording: detached when it ends, as on
  // native.
  private canvas: JsiSkCanvas | null = null;

  constructor(ctx: WebContext) {
    super(ctx, ctx.module._sk_picture_recorder_new(), "PictureRecorder", (p) =>
      ctx.module._sk_picture_recorder_delete(p)
    );
  }

  private detachCanvas() {
    this.canvas?.detach();
    this.canvas = null;
  }

  beginRecording(bounds?: SkRect) {
    // A new recording replaces the previous one.
    this.detachCanvas();
    const b = bounds ?? { x: 0, y: 0, width: 2_000_000, height: 2_000_000 };
    this.canvas = new JsiSkCanvas(
      this.ctx,
      this.ctx.module._sk_picture_recorder_begin(
        HostObject.fromValue(this),
        b.x,
        b.y,
        b.width,
        b.height
      ),
      this
    );
    return this.canvas;
  }

  finishRecordingAsPicture() {
    const pointer = this.ctx.module._sk_picture_recorder_finish(
      HostObject.fromValue(this)
    );
    this.detachCanvas();
    return new JsiSkPicture(this.ctx, pointer);
  }

  [Symbol.dispose](): void {
    this.detachCanvas();
    super[Symbol.dispose]();
  }
}

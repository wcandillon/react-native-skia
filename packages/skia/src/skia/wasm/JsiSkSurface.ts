import type { SkCanvas, SkImage, SkRect, SkSurface } from "../types";
import { SkiaInternalError, SkiaValidationError } from "../types/Errors";

import type { WebContext } from "./Host";
import { RefHostObject, HostObject } from "./Host";
import { JsiSkCanvas } from "./JsiSkCanvas";
import { JsiSkImage } from "./JsiSkImage";

/** A Graphite surface on the device of the page. */
export class JsiSkSurface
  extends RefHostObject<"Surface">
  implements SkSurface
{
  private canvas?: JsiSkCanvas;

  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "Surface");
  }

  [Symbol.dispose](): void {
    if (this.pointer !== 0 && this.canvas) {
      // What was drawn and not flushed reaches the GPU, as on native; the
      // canvas goes with the surface.
      this.flush();
      this.canvas.detach();
    }
    super[Symbol.dispose]();
  }

  flush(_sync?: boolean) {
    // Submits what every surface drew so far.
    this.ctx.module._sk_submit();
  }

  flushAsync() {
    this.flush();
    return Promise.resolve();
  }

  width() {
    return this.ctx.module._sk_surface_width(HostObject.fromValue(this));
  }

  height() {
    return this.ctx.module._sk_surface_height(HostObject.fromValue(this));
  }

  getCanvas(): SkCanvas {
    // One wrapper per surface, as on native: every call hands back the same
    // canvas.
    if (!this.canvas) {
      this.canvas = new JsiSkCanvas(
        this.ctx,
        this.ctx.module._sk_offscreen_canvas(HostObject.fromValue(this)),
        this
      );
    }
    return this.canvas;
  }

  asImage(): SkImage {
    return this.makeImageSnapshot();
  }

  makeImageSnapshot(bounds?: SkRect, outputImage?: SkImage): SkImage {
    const { module } = this.ctx;
    const surface = HostObject.fromValue(this);
    const handle = bounds
      ? module._sk_surface_snapshot_rect(
          surface,
          Math.trunc(bounds.x),
          Math.trunc(bounds.y),
          Math.trunc(bounds.x) + Math.trunc(bounds.width),
          Math.trunc(bounds.y) + Math.trunc(bounds.height)
        )
      : module._sk_offscreen_snapshot(surface);
    // Without a snapshot (bounds outside of the surface), outputImage keeps
    // its previous content, as on native.
    if (handle === 0) {
      if (bounds) {
        throw new SkiaValidationError(
          "makeImageSnapshot: the bounds lie outside of the surface"
        );
      }
      throw new SkiaInternalError("makeImageSnapshot: the snapshot failed");
    }
    if (outputImage instanceof JsiSkImage) {
      // The output image takes the new pixels.
      outputImage.setHandle(handle);
      return outputImage;
    }
    return new JsiSkImage(this.ctx, handle);
  }
}

import type { CanvasKit, Surface } from "canvaskit-wasm";

import type { SkCanvas, SkImage, SkRect, SkSurface } from "../types";
import { SkiaValidationError } from "../types/Errors";

import { HostObject } from "./Host";
import { JsiSkCanvas } from "./JsiSkCanvas";
import { JsiSkImage } from "./JsiSkImage";
import { JsiSkRect } from "./JsiSkRect";
import type { ContextLease } from "./SharedWebGLContext";

export class JsiSkSurface
  extends HostObject<Surface, "Surface">
  implements SkSurface
{
  constructor(
    CanvasKit: CanvasKit,
    ref: Surface,
    // The WebGL context a GPU surface was built on, if any: once the browser
    // took that context away, the surface is gone with it.
    private readonly lease?: ContextLease
  ) {
    super(CanvasKit, ref, "Surface");
  }

  private canvas?: JsiSkCanvas;

  private assertAlive() {
    if (this.lease && !this.lease.isAlive()) {
      throw new Error(
        "The WebGL context this surface was created on was lost: create a new surface."
      );
    }
  }

  [Symbol.dispose]() {
    this.ref.dispose();
  }

  flush(_sync?: boolean) {
    this.assertAlive();
    // CanvasKit has no separate CPU sync; flush() is sufficient on the web backend.
    this.ref.flush();
  }

  flushAsync() {
    this.assertAlive();
    // CanvasKit reports no completion: the draws are with the browser.
    this.ref.flush();
    return Promise.resolve();
  }

  width() {
    return this.ref.width();
  }

  height() {
    return this.ref.height();
  }

  getCanvas(): SkCanvas {
    this.assertAlive();
    // One wrapper per surface, as on native: every call hands back the same
    // canvas.
    if (!this.canvas) {
      this.canvas = new JsiSkCanvas(this.CanvasKit, this.ref.getCanvas());
    }
    return this.canvas;
  }

  asImage(): SkImage {
    // CanvasKit has no image sharing the backing of a surface.
    return this.makeImageSnapshot();
  }

  makeImageSnapshot(bounds?: SkRect, outputImage?: JsiSkImage): SkImage {
    this.assertAlive();
    const image = this.ref.makeImageSnapshot(
      bounds
        ? Array.from(JsiSkRect.fromValue(this.CanvasKit, bounds))
        : undefined
    );
    // Typed as non-nullable, but null when Skia cannot make the snapshot
    // (bounds outside of the surface): outputImage then keeps its previous
    // content, as on native.
    if (!image) {
      throw new SkiaValidationError(
        "makeImageSnapshot: the bounds lie outside of the surface"
      );
    }
    if (outputImage) {
      outputImage.ref = image;
    }
    return new JsiSkImage(this.CanvasKit, image);
  }
}

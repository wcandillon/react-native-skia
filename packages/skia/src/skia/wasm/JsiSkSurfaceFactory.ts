import type {
  GPUTextureHandle,
  SkSurface,
  SurfaceFactory,
  SurfaceOptions,
} from "../types";
import { ColorSpace } from "../types";
import { SkiaOutOfMemoryError, SkiaValidationError } from "../types/Errors";

import type { WebContext } from "./Host";
import { Host } from "./Host";
import { JsiSkSurface } from "./JsiSkSurface";

// Throws a SkiaValidationError for a size no surface can have.
const validateSize = (method: string, width: number, height: number) => {
  if (!(width >= 1 && height >= 1)) {
    throw new SkiaValidationError(
      `${method}: the size must be at least 1x1, got ${width}x${height}`
    );
  }
};

export class JsiSkSurfaceFactory extends Host implements SurfaceFactory {
  constructor(ctx: WebContext) {
    super(ctx);
  }

  // Graphite only: a "raster" surface is on the GPU too.
  MakeRaster(width: number, height: number): SkSurface {
    validateSize("MakeRaster", width, height);
    return this.make("MakeRaster", width, height);
  }

  MakeOffscreen(
    width: number,
    height: number,
    opts?: SurfaceOptions
  ): SkSurface {
    validateSize("MakeOffscreen", width, height);
    return this.make("MakeOffscreen", width, height, opts);
  }

  private make(
    method: string,
    width: number,
    height: number,
    opts?: SurfaceOptions
  ): SkSurface {
    const p3 = opts?.colorSpace === ColorSpace.DisplayP3 ? 1 : 0;
    const pointer = this.ctx.module._sk_offscreen_new_in(width, height, p3);
    if (pointer === 0) {
      throw new SkiaOutOfMemoryError(
        `${method}: no GPU memory for a ${width}x${height} surface`
      );
    }
    return new JsiSkSurface(this.ctx, pointer);
  }

  /** On the web, `texture` is a GPUTexture of the device Skia draws with. */
  MakeFromGPUTexture(texture: GPUTextureHandle): SkSurface {
    const { module } = this.ctx;
    if (typeof texture === "bigint") {
      throw new Error(
        "On the web, Skia.Surface.MakeFromGPUTexture() takes a GPUTexture of the device Skia draws with."
      );
    }
    const imported = module.WebGPU.importJsTexture(
      texture as unknown as GPUTexture
    );
    return new JsiSkSurface(
      this.ctx,
      this.ctx.check(module._sk_surface_from_texture(imported))
    );
  }
}

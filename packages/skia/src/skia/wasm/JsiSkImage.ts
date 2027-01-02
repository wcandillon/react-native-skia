import type {
  FilterMode,
  MipmapMode,
  SkImage,
  ImageFormat,
  ImageInfo,
  SkMatrix,
  TileMode,
  SkShader,
} from "../types";
import { AlphaType, ColorType } from "../types";
import { SkiaInternalError, SkiaValidationError } from "../types/Errors";

import { encodeWithSkia, toBase64 } from "./Codecs";
import type { WebContext } from "./Host";
import { HostObject, throwNotAvailableOnWeb } from "./Host";
import { JsiSkMatrix } from "./JsiSkMatrix";
import { JsiSkShader } from "./JsiSkShader";
import {
  createImageTexture,
  generateMipmaps,
  mipLevelCountOf,
} from "./Textures";

/**
 * Reads the pixels of an image of the store: RGBA, unpremultiplied, row by
 * row. The GPU answers through the event loop, hence the promise.
 */
export const readImagePixels = async (ctx: WebContext, handle: number) => {
  const { module } = ctx;
  const size = module._sk_image_size(handle) >> 2;
  if (size === 0) {
    throw new Error("The image was disposed.");
  }
  const width = module.HEAPF32[size];
  const height = module.HEAPF32[size + 1];
  const request = ctx.check(module._sk_image_read_pixels(handle));
  try {
    for (;;) {
      await new Promise((resolve) => setTimeout(resolve, 0));
      module._sk_tick();
      const status = module._sk_readback_status(request);
      if (status === 2) {
        throw new Error("The pixels of the image could not be read.");
      }
      if (status === 1) {
        const pixels = module._sk_readback_pixels(request);
        return {
          width,
          height,
          data: module.HEAPU8.slice(pixels, pixels + width * height * 4),
        };
      }
    }
  } finally {
    module._sk_readback_free(request);
  }
};

// Zeroed pixels of `info`, in the typed array readPixels() resolves to.
export const zeroPixels = (info: ImageInfo): Float32Array | Uint8Array => {
  const count = info.width * info.height;
  switch (info.colorType) {
    case ColorType.RGBA_F32:
      return new Float32Array(count * 4);
    case ColorType.Alpha_8:
    case ColorType.Gray_8:
      return new Uint8Array(count);
    case ColorType.RGB_565:
    case ColorType.ARGB_4444:
      return new Uint8Array(count * 2);
    case ColorType.RGBA_F16Norm:
    case ColorType.RGBA_F16:
    case ColorType.RGB_F16F16F16x:
    case ColorType.BGRA_10101010_XR:
    case ColorType.RGBA_10x6:
      return new Uint8Array(count * 8);
    default:
      return new Uint8Array(count * 4);
  }
};

/** Throws a SkiaValidationError for an image info that describes no pixels. */
export const validateReadInfo = (info: ImageInfo) => {
  if (
    info.width <= 0 ||
    info.height <= 0 ||
    info.colorType === ColorType.Unknown
  ) {
    throw new SkiaValidationError(
      `readPixels: the image info describes no pixels (${info.width}x${info.height}, or an unknown color type)`
    );
  }
};

/**
 * What readPixels() resolves to, as on native: the converted pixels, zeros
 * for a rectangle entirely outside of the image, and a SkiaInternalError for
 * a color type they cannot be converted to.
 */
export const readbackPixels = (
  pixels: { width: number; height: number; data: Uint8Array },
  srcX: number,
  srcY: number,
  info: ImageInfo
): Float32Array | Uint8Array => {
  validateReadInfo(info);
  const converted = convertPixels(pixels, srcX, srcY, info);
  if (converted !== null) {
    return converted;
  }
  if (
    srcX >= pixels.width ||
    srcY >= pixels.height ||
    srcX + info.width <= 0 ||
    srcY + info.height <= 0
  ) {
    return zeroPixels(info);
  }
  throw new SkiaInternalError(
    "readPixels: the pixels cannot be converted to the image info"
  );
};

/**
 * The rectangle (srcX, srcY, info.width, info.height) of the pixels of an
 * image (RGBA, unpremultiplied) under `info`: RGBA_8888, BGRA_8888 or
 * RGBA_F32, premultiplied or not. The part outside of the image stays zero;
 * null when the rectangle misses the image or for another color type.
 */
export const convertPixels = (
  pixels: { width: number; height: number; data: Uint8Array },
  srcX: number,
  srcY: number,
  info: ImageInfo
) => {
  const { width, height, data } = pixels;
  const { width: w, height: h, colorType } = info;
  if (
    w <= 0 ||
    h <= 0 ||
    srcX >= width ||
    srcY >= height ||
    srcX + w <= 0 ||
    srcY + h <= 0
  ) {
    return null;
  }
  if (
    colorType !== ColorType.RGBA_8888 &&
    colorType !== ColorType.BGRA_8888 &&
    colorType !== ColorType.RGBA_F32
  ) {
    return null;
  }
  const premul =
    info.alphaType === AlphaType.Premul || info.alphaType === AlphaType.Opaque;
  const float = colorType === ColorType.RGBA_F32;
  const bgra = colorType === ColorType.BGRA_8888;
  const out = float ? new Float32Array(w * h * 4) : new Uint8Array(w * h * 4);
  for (let y = 0; y < h; y++) {
    const sy = srcY + y;
    if (sy < 0 || sy >= height) {
      continue;
    }
    for (let x = 0; x < w; x++) {
      const sx = srcX + x;
      if (sx < 0 || sx >= width) {
        continue;
      }
      const s = (sy * width + sx) * 4;
      const d = (y * w + x) * 4;
      const a = data[s + 3];
      for (let c = 0; c < 4; c++) {
        let v = data[s + (bgra && c < 3 ? 2 - c : c)];
        if (premul && c < 3) {
          v = float ? (v * a) / 255 : Math.round((v * a) / 255);
        }
        out[d + c] = float ? v / 255 : v;
      }
    }
  }
  return out;
};

/**
 * The sampling the exports of rn_canvas.cpp and rn_image.cpp take: a filter
 * mode and a mipmap mode, or -1, 0 and the cubic resampler (B, C).
 */
export type Sampling = [number, number, number, number];

// A handle of the store, which the images that makeRasterImage() resolves to
// share: the last one releases it.
class SharedHandle {
  private count = 1;

  constructor(
    private readonly ctx: WebContext,
    readonly value: number
  ) {}

  retain() {
    this.count++;
    return this;
  }

  release() {
    this.count--;
    if (this.count === 0) {
      this.ctx.module._sk_resource_release(this.value);
    }
  }
}

// The safety net of images. The handle of an image can change (setHandle):
// the registry holds a cell rather than the handle.
interface Cell {
  handle: SharedHandle | null;
}
const registry = new FinalizationRegistry<Cell>((cell) =>
  cell.handle?.release()
);

/**
 * An image is a handle of skia-wasm's store, on the GPU: Graphite draws GPU
 * images only. Decoding and encoding (codecs) are not available on the web
 * yet, only in Node (see Codecs.ts): images come from a GPUTexture, a surface or a picture.
 */
export class JsiSkImage extends HostObject<"Image"> implements SkImage {
  private readonly cell: Cell;
  // Whether makeTextureImage() gave it mipmaps.
  private mipmapped = false;

  /** `handle` is null for an image without pixels: see MakeNull(). */
  constructor(ctx: WebContext, handle: number | SharedHandle | null) {
    const shared =
      typeof handle === "number" ? new SharedHandle(ctx, handle) : handle;
    // Released through the cell.
    super(ctx, shared?.value ?? 0, "Image", null, shared === null);
    this.cell = { handle: shared };
    // The cell holds the context, which is not to be enumerated (see Host).
    Object.defineProperty(this, "cell", { enumerable: false });
    registry.register(this, this.cell, this);
  }

  /** An image without pixels, for makeImageSnapshot() to fill. */
  static MakeNull(ctx: WebContext) {
    return new JsiSkImage(ctx, null);
  }

  /** Takes over `handle` in place of the current one (outputImage). */
  setHandle(handle: number) {
    this.cell.handle?.release();
    this.pointer = handle;
    this.cell.handle = new SharedHandle(this.ctx, handle);
    this.empty = false;
    this.mipmapped = false;
  }

  [Symbol.dispose](): void {
    registry.unregister(this);
    this.cell.handle?.release();
    this.cell.handle = null;
    super[Symbol.dispose]();
  }

  private size() {
    if (this.empty) {
      return { width: 0, height: 0 };
    }
    const at = this.ctx.module._sk_image_size(HostObject.fromValue(this)) >> 2;
    if (at === 0) {
      throw new Error("The image was disposed.");
    }
    const heap = this.ctx.module.HEAPF32;
    return { width: heap[at], height: heap[at + 1] };
  }

  height() {
    return this.size().height;
  }

  width() {
    return this.size().width;
  }

  getImageInfo(): ImageInfo {
    const { width, height } = this.size();
    const opaque =
      !this.empty &&
      this.ctx.module._sk_image_is_opaque(HostObject.fromValue(this)) === 1;
    return {
      width,
      height,
      colorType: ColorType.RGBA_8888,
      alphaType: opaque ? AlphaType.Opaque : AlphaType.Premul,
    };
  }

  /** Images live on the GPU, unless Skia draws on the CPU. */
  isTextureBacked() {
    return !this.ctx.cpu;
  }

  private makeShader(
    tx: TileMode,
    ty: TileMode,
    sampling: Sampling,
    localMatrix?: SkMatrix
  ): SkShader {
    const { scratch, module } = this.ctx;
    scratch.reset();
    const matrix = localMatrix
      ? scratch.floats(JsiSkMatrix.fromValue(localMatrix))
      : 0;
    return new JsiSkShader(
      this.ctx,
      module._sk_image_make_shader(
        HostObject.fromValue(this),
        tx,
        ty,
        ...sampling,
        matrix
      )
    );
  }

  makeShaderOptions(
    tx: TileMode,
    ty: TileMode,
    fm: FilterMode,
    mm: MipmapMode,
    localMatrix?: SkMatrix
  ): SkShader {
    return this.makeShader(tx, ty, [fm, mm, 0, 0], localMatrix);
  }

  makeShaderCubic(
    tx: TileMode,
    ty: TileMode,
    B: number,
    C: number,
    localMatrix?: SkMatrix
  ): SkShader {
    return this.makeShader(tx, ty, [-1, 0, B, C], localMatrix);
  }

  // Async: they reject rather than throw.
  async encodeToBytes(
    fmt?: ImageFormat,
    quality?: number
  ): Promise<Uint8Array> {
    if (!this.ctx.codecs) {
      return throwNotAvailableOnWeb("Encoding an image");
    }
    return encodeWithSkia(
      this.ctx,
      () => readImagePixels(this.ctx, HostObject.fromValue(this)),
      fmt,
      quality
    );
  }

  async encodeToBase64(fmt?: ImageFormat, quality?: number): Promise<string> {
    return toBase64(await this.encodeToBytes(fmt, quality));
  }

  async readPixels(srcX?: number, srcY?: number, imageInfo?: ImageInfo) {
    if (imageInfo !== undefined) {
      validateReadInfo(imageInfo);
    }
    const pixels = await readImagePixels(this.ctx, HostObject.fromValue(this));
    // By default, the whole image as it is: premultiplied.
    const info = imageInfo ?? {
      width: pixels.width,
      height: pixels.height,
      colorType: ColorType.RGBA_8888,
      alphaType: AlphaType.Premul,
    };
    return readbackPixels(
      pixels,
      Math.trunc(srcX ?? 0),
      Math.trunc(srcY ?? 0),
      info
    );
  }

  /**
   * The image is already on the GPU: it is returned as it is, unless it needs
   * mipmaps. Then it is copied to a texture that has them.
   */
  makeTextureImage(opts?: { mipmapped?: boolean }): SkImage {
    if (opts?.mipmapped !== true || this.mipmapped || this.empty) {
      return this;
    }
    const { width, height } = this.size();
    const mipLevelCount = mipLevelCountOf(width, height);
    if (mipLevelCount === 1) {
      return this;
    }
    const { ctx } = this;
    const { module } = ctx;
    const handle = HostObject.fromValue(this);
    if (ctx.cpu) {
      const copy = new JsiSkImage(
        ctx,
        ctx.check(module._sk_image_with_mipmaps(handle))
      );
      copy.mipmapped = true;
      return copy;
    }
    const texture = createImageTexture(ctx, width, height, mipLevelCount);
    const surface = ctx.check(
      module._sk_surface_from_texture(module.WebGPU.importJsTexture(texture))
    );
    const nearest: Sampling = [0, 0, 0, 0];
    module._sk_canvas_draw_image_sampled(
      module._sk_offscreen_canvas(surface),
      handle,
      0,
      0,
      ...nearest,
      0
    );
    // The first level has to be drawn before the others are made from it.
    module._sk_submit();
    module._sk_unref(surface);
    generateMipmaps(ctx, texture);
    const image = new JsiSkImage(
      ctx,
      ctx.check(
        module._sk_image_from_texture(
          module.WebGPU.importJsTexture(texture),
          module._sk_image_is_opaque(handle)
        )
      )
    );
    image.mipmapped = true;
    return image;
  }

  // There are no CPU images on the web: Graphite only draws GPU images, and
  // what would need the CPU copy (reading pixels) is asynchronous anyway. The
  // promise resolves to another image of the same pixels, which is disposed on
  // its own, as on native.
  async makeRasterImage(): Promise<SkImage> {
    const { handle } = this.cell;
    if (handle === null) {
      throw new Error(`The Image ${this.empty ? "is empty" : "was disposed"}.`);
    }
    const image = new JsiSkImage(this.ctx, handle.retain());
    image.mipmapped = this.mipmapped;
    return image;
  }
}

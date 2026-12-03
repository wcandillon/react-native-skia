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

import type { WebContext } from "./Host";
import { HostObject, throwNotAvailableOnWeb } from "./Host";
import { JsiSkMatrix } from "./JsiSkMatrix";
import { JsiSkShader } from "./JsiSkShader";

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

// The safety net of images. The handle of an image can change (setHandle):
// the registry holds a cell rather than the handle.
interface Cell {
  release: (handle: number) => void;
  handle: number;
}
const registry = new FinalizationRegistry<Cell>((cell) => {
  if (cell.handle !== 0) {
    cell.release(cell.handle);
  }
});

/**
 * An image is a handle of skia-wasm's store, on the GPU: Graphite draws GPU
 * images only. Decoding and encoding (codecs) are not available on the web
 * yet: images come from a GPUTexture, a surface or a picture.
 */
export class JsiSkImage extends HostObject<"Image"> implements SkImage {
  private readonly cell: Cell;
  // An image of Skia.Image.MakeNull(), until a snapshot fills it.
  private empty = false;

  constructor(ctx: WebContext, handle: number) {
    // Released through the cell.
    super(ctx, handle, "Image", null);
    this.cell = { release: (h) => ctx.module._sk_resource_release(h), handle };
    registry.register(this, this.cell, this);
  }

  /** An image without pixels, for makeImageSnapshot() to fill. */
  static MakeNull(ctx: WebContext) {
    // -1 gets past the check of a null pointer, then goes.
    const image = new JsiSkImage(ctx, -1);
    image.pointer = 0;
    image.cell.handle = 0;
    image.empty = true;
    return image;
  }

  /** Takes over `handle` in place of the current one (outputImage). */
  setHandle(handle: number) {
    if (this.cell.handle !== 0) {
      this.cell.release(this.cell.handle);
    }
    this.pointer = handle;
    this.cell.handle = handle;
    this.empty = false;
  }

  [Symbol.dispose](): void {
    if (this.cell.handle !== 0) {
      registry.unregister(this);
      this.cell.release(this.cell.handle);
      this.cell.handle = 0;
    }
    this.empty = false;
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

  /** Always: images live on the GPU. */
  isTextureBacked() {
    return true;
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

  encodeToBytes(_fmt?: ImageFormat, _quality?: number): Promise<Uint8Array> {
    return throwNotAvailableOnWeb("Encoding an image");
  }

  encodeToBase64(_fmt?: ImageFormat, _quality?: number): Promise<string> {
    return throwNotAvailableOnWeb("Encoding an image");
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

  makeTextureImage(_opts?: { mipmapped?: boolean }): SkImage {
    // Already on the GPU.
    return this;
  }

  // There are no CPU images on the web: Graphite only draws GPU images, and
  // what would need the CPU copy (reading pixels) is asynchronous anyway.
  makeRasterImage(): Promise<SkImage> {
    return Promise.resolve(this);
  }
}

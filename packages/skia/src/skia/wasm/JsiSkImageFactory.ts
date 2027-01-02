import type {
  SkData,
  ImageInfo,
  SkImage,
  ImageFactory,
  GPUTextureHandle,
} from "../types";
import { AlphaType, ColorType } from "../types";
import {
  SkiaDecodeError,
  SkiaOutOfMemoryError,
  SkiaValidationError,
} from "../types/Errors";

import { decodeWithSkia } from "./Codecs";
import { canDecodeImages, decodeImage, imageOf } from "./Decode";
import type { WebContext } from "./Host";
import { Host, throwNotAvailableOnWeb } from "./Host";
import { JsiSkData } from "./JsiSkData";
import { JsiSkImage } from "./JsiSkImage";
import { createImageTexture } from "./Textures";

/**
 * Images on the web are on the GPU: from a GPUTexture, pixels uploaded to
 * one, a surface, a picture, or encoded bytes that the browser decodes (see
 * MakeFromEncodedAsync).
 */
export class JsiSkImageFactory extends Host implements ImageFactory {
  constructor(ctx: WebContext) {
    super(ctx);
  }

  MakeNull(): SkImage {
    return JsiSkImage.MakeNull(this.ctx);
  }

  MakeFromNativeBuffer(_buffer: CanvasImageSource): SkImage {
    return throwNotAvailableOnWeb("An image from a native buffer");
  }

  MakeFromEncoded(encoded: SkData): SkImage {
    if (this.ctx.codecs) {
      return new JsiSkImage(
        this.ctx,
        decodeWithSkia(this.ctx, JsiSkData.fromValue(encoded))
      );
    }
    return throwNotAvailableOnWeb(
      "Decoding an image synchronously",
      "See Skia.Image.MakeFromEncodedAsync."
    );
  }

  /**
   * Decodes with createImageBitmap(), off the JS thread, into a texture of
   * the device: the image is on the GPU.
   */
  async MakeFromEncodedAsync(encoded: SkData): Promise<SkImage> {
    if (!canDecodeImages()) {
      // Node: what MakeFromEncoded does, with the error of the asynchronous
      // decoders.
      try {
        return this.MakeFromEncoded(encoded);
      } catch (e) {
        throw e instanceof SkiaDecodeError ? decodeError() : e;
      }
    }
    const texture = await decodeImage(this.ctx, JsiSkData.fromValue(encoded));
    if (texture === null) {
      throw decodeError();
    }
    return imageOf(this.ctx, texture);
  }

  /**
   * An image of pixels in memory, uploaded to a texture of the device:
   * RGBA_8888, RGB_888x, BGRA_8888 or RGBA_F32, rows `bytesPerRow` apart.
   * Throws a SkiaValidationError for an invalid image info, or data shorter
   * than `bytesPerRow * height`.
   */
  MakeRaster(info: ImageInfo, data: SkData, bytesPerRow: number): SkImage {
    const { width, height, colorType, alphaType } = info;
    const bytes = JsiSkData.fromValue(data);
    const bytesPerPixel = rasterBytesPerPixel(colorType);
    if (
      width <= 0 ||
      height <= 0 ||
      bytesPerRow < width * bytesPerPixel ||
      bytes.byteLength < bytesPerRow * (height - 1) + width * bytesPerPixel
    ) {
      throw new SkiaValidationError(
        "Image.MakeRaster: the image info is invalid, or bytesPerRow is less than a row of pixels, or the data is shorter than bytesPerRow * height"
      );
    }
    const opaque =
      alphaType === AlphaType.Opaque || colorType === ColorType.RGB_888x;
    const convert = () =>
      toPremulRGBA(
        bytes,
        width,
        height,
        bytesPerRow,
        colorType,
        // sk_image_from_texture wraps the texture as premultiplied.
        alphaType === AlphaType.Unpremul && !opaque
      );
    if (this.ctx.cpu) {
      return this.fromPixels(convert(), width, height, opaque);
    }
    // Before the pixels are converted: it throws for a size over the limit.
    const texture = createImageTexture(this.ctx, width, height);
    const rgba = convert();
    this.ctx.device.queue.writeTexture(
      { texture },
      rgba,
      { bytesPerRow: width * 4, rowsPerImage: height },
      [width, height]
    );
    const { module } = this.ctx;
    return new JsiSkImage(
      this.ctx,
      this.ctx.check(
        module._sk_image_from_texture(
          module.WebGPU.importJsTexture(texture),
          opaque ? 1 : 0
        )
      )
    );
  }

  // An image in the memory of wasm, for the CPU.
  private fromPixels(
    rgba: Uint8Array,
    width: number,
    height: number,
    opaque: boolean
  ) {
    const { module } = this.ctx;
    const pixels = module._malloc(rgba.length);
    if (pixels === 0) {
      throw new SkiaOutOfMemoryError(
        `Image.MakeRaster: no memory for a ${width}x${height} image`
      );
    }
    module.HEAPU8.set(rgba, pixels);
    // 1 is premultiplied and 2 opaque.
    const handle = module._sk_image_from_pixels(
      pixels,
      width,
      height,
      opaque ? 2 : 1
    );
    module._free(pixels);
    return new JsiSkImage(this.ctx, this.ctx.check(handle));
  }

  /**
   * On the web, `texture` is a GPUTexture of the device Skia draws with
   * (`device` of the context). The image shares it, without a copy.
   */
  MakeFromGPUTexture(texture: GPUTextureHandle): SkImage {
    const { module } = this.ctx;
    if (typeof texture === "bigint" || !isGPUTexture(texture)) {
      throw new Error(
        "On the web, Skia.Image.MakeFromGPUTexture() takes a GPUTexture of the device Skia draws with."
      );
    }
    const imported = module.WebGPU.importJsTexture(texture);
    return new JsiSkImage(
      this.ctx,
      this.ctx.check(module._sk_image_from_texture(imported, 0))
    );
  }

  MakeGPUTextureFromImage(_image: SkImage): bigint {
    throw new Error(
      "Skia.Image.MakeGPUTextureFromImage() is not available on the web: there are no native texture handles. Draw into a surface of Skia.Surface.MakeFromGPUTexture() instead."
    );
  }
}

const decodeError = () =>
  new SkiaDecodeError("Could not decode the image", "image");

const isGPUTexture = (value: unknown): value is GPUTexture =>
  typeof value === "object" &&
  value !== null &&
  "createView" in value &&
  "format" in value;

const rasterBytesPerPixel = (colorType: ColorType) => {
  switch (colorType) {
    case ColorType.RGBA_8888:
    case ColorType.RGB_888x:
    case ColorType.BGRA_8888:
      return 4;
    case ColorType.RGBA_F32:
      return 16;
    default:
      throw new Error(
        `Skia.Image.MakeRaster() on the web takes RGBA_8888, RGB_888x, BGRA_8888 or RGBA_F32 pixels, not the color type ${ColorType[colorType] ?? colorType}.`
      );
  }
};

// The pixels as tightly packed RGBA8, premultiplied when `premultiply`.
const toPremulRGBA = (
  bytes: Uint8Array,
  width: number,
  height: number,
  bytesPerRow: number,
  colorType: ColorType,
  premultiply: boolean
) => {
  const out = new Uint8Array(width * height * 4);
  const floats =
    colorType === ColorType.RGBA_F32
      ? new Float32Array(
          bytes.buffer.slice(
            bytes.byteOffset,
            bytes.byteOffset + bytesPerRow * (height - 1) + width * 16
          )
        )
      : null;
  const toByte = (v: number) => Math.round(Math.min(1, Math.max(0, v)) * 255);
  for (let y = 0; y < height; y++) {
    for (let x = 0; x < width; x++) {
      const d = (y * width + x) * 4;
      if (floats) {
        const s = (y * bytesPerRow) / 4 + x * 4;
        for (let c = 0; c < 4; c++) {
          out[d + c] = toByte(floats[s + c]);
        }
      } else {
        const s = y * bytesPerRow + x * 4;
        const bgra = colorType === ColorType.BGRA_8888;
        out[d] = bytes[s + (bgra ? 2 : 0)];
        out[d + 1] = bytes[s + 1];
        out[d + 2] = bytes[s + (bgra ? 0 : 2)];
        out[d + 3] = colorType === ColorType.RGB_888x ? 255 : bytes[s + 3];
      }
      if (premultiply) {
        const a = out[d + 3];
        for (let c = 0; c < 3; c++) {
          out[d + c] = Math.round((out[d + c] * a) / 255);
        }
      }
    }
  }
  return out;
};

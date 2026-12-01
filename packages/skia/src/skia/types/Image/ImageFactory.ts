import type { SkData } from "../Data";
import type { SkiaDecodeError } from "../Errors";
import type { GPUTextureHandle } from "../GPUTexture";

import type { ColorType } from "./ColorType";
import type { SkImage } from "./Image";

export enum AlphaType {
  Unknown,
  Opaque,
  Premul,
  Unpremul,
}

export interface ImageInfo {
  alphaType: AlphaType;
  // TODO: add support for color space
  // colorSpace: ColorSpace;
  colorType: ColorType;
  height: number;
  width: number;
}

export interface ImageFactory {
  MakeNull: () => SkImage;
  /**
   * Return an Image backed by the encoded data, but attempt to defer decoding until the image
   * is actually used/drawn. This deferral allows the system to cache the result, either on the
   * CPU or on the GPU, depending on where the image is drawn.
   * This decoding uses the codecs that have been compiled into CanvasKit. If the bytes are
   * invalid (or an unrecognized codec), null will be returned. See Image.h for more details.
   * @param data - Data object with bytes of data
   * @returns If the encoded format is not supported, or subset is outside of the bounds of the decoded
   *  image, nullptr is returned.
   */
  MakeFromEncoded: (encoded: SkData) => SkImage | null;

  /**
   * Decodes the given bytes off the JS thread and resolves to the decoded
   * image (a raster image: drawing it uploads it to the GPU on the first
   * frame that draws it). Rejects with a {@link SkiaDecodeError} (format
   * "image") when the bytes are not an image Skia can decode.
   * @param encoded - Data object with the bytes of an image file
   */
  MakeFromEncodedAsync: (encoded: SkData) => Promise<SkImage>;

  /**
   * Web only. Creates an image from a `CanvasImageSource`: an
   * `HTMLVideoElement`, an `ImageBitmap`, a canvas, an `HTMLImageElement`...
   *
   * On native platforms, camera and video frames are rendered into a texture
   * of the shared device by React Native WebGPU
   * (`queue.copyExternalImageToTexture()`), and the texture is wrapped with
   * {@link MakeFromGPUTexture}. Calling this method there throws.
   *
   * @param source The image source
   */
  MakeFromNativeBuffer: (source: CanvasImageSource) => SkImage;

  /**
   * Returns a raster (CPU) image with the given pixel data and format.
   * The pixel data is always copied: the image is not modifiable after
   * creation. Drawing the image uploads it on the first frame that draws
   * it, once, shared by every canvas; call `makeTextureImage()` on it to
   * upload it beforehand.
   *
   * @param info
   * @param data - bytes representing the pixel data.
   * @param bytesPerRow
   */
  MakeRaster(
    info: ImageInfo,
    data: SkData,
    bytesPerRow: number
  ): SkImage | null;

  /**
   * Creates an SkImage from a WebGPU texture, without copying it.
   * The texture must be created with React Native WebGPU on the shared
   * device (importDevice(Skia.getNativeDevice())) with the TEXTURE_BINDING
   * usage. The image takes its own reference to the texture, so it stays
   * valid even if the JS GPUTexture is garbage collected; do not call
   * texture.destroy() while the image is in use, as destroy() releases the
   * GPU resource regardless of references.
   *
   * Native only.
   *
   * @param texture - The GPUTexture (see {@link GPUTextureHandle})
   * @returns An SkImage sampling the texture, or throws if the texture is invalid
   */
  MakeFromGPUTexture(texture: GPUTextureHandle): SkImage;

  /**
   * Draws an SkImage into a new WebGPU texture on the shared device.
   * The returned pointer carries one reference and must be adopted exactly
   * once with React Native WebGPU's adoptTexture(), which builds the
   * GPUTexture and owns the reference from then on.
   *
   * Native only.
   *
   * @param image - The SkImage to draw into the texture
   * @returns A WGPUTexture pointer for adoptTexture(), or throws on failure
   */
  MakeGPUTextureFromImage(image: SkImage): bigint;
}

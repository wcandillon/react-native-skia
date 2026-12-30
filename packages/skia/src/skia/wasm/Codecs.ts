/**
 * The codecs of skia-wasm, for Node: a browser decodes with its own (see
 * Decode.ts), and Node has none. A context uses them when it was made with
 * `codecs`.
 */
import { ImageFormat } from "../types";
import {
  SkiaDecodeError,
  SkiaInternalError,
  SkiaValidationError,
} from "../types/Errors";

import type { WebContext } from "./Host";

// The formats of sk_encode.
const encodedFormat = (format: ImageFormat) => {
  switch (format) {
    case ImageFormat.PNG:
      return 0;
    case ImageFormat.JPEG:
      return 1;
    case ImageFormat.WEBP:
      return 2;
    default:
      throw new SkiaValidationError(
        "encodeToBytes: the format must be ImageFormat.PNG, ImageFormat.JPEG or ImageFormat.WEBP"
      );
  }
};

/** Decodes a PNG, JPEG, GIF or WebP file: the handle of an image. */
export const decodeWithSkia = (ctx: WebContext, bytes: Uint8Array) => {
  const { module } = ctx;
  const pointer = module._malloc(bytes.length);
  module.HEAPU8.set(bytes, pointer);
  const handle = module._sk_image_decode(pointer, bytes.length);
  module._free(pointer);
  if (handle === 0) {
    throw new SkiaDecodeError(
      "Image.MakeFromEncoded: the data is not an image format Skia can decode",
      "image"
    );
  }
  return handle;
};

/**
 * Encodes what `readPixels` resolves to: RGBA pixels, unpremultiplied. The
 * format is checked before they are read. Unlike on native, WebP is lossy at
 * a quality of 100 too: sk_encode has no lossless mode.
 */
export const encodeWithSkia = async (
  ctx: WebContext,
  readPixels: () => Promise<{
    width: number;
    height: number;
    data: Uint8Array;
  }>,
  fmt: ImageFormat = ImageFormat.PNG,
  quality = 100
) => {
  const format = encodedFormat(fmt);
  const { width, height, data } = await readPixels();
  const { module } = ctx;
  const pixels = module._malloc(data.length);
  module.HEAPU8.set(data, pixels);
  const encoded = module._sk_encode(pixels, width, height, format, quality);
  module._free(pixels);
  if (encoded === 0) {
    throw new SkiaInternalError("encodeToBytes: encoding the image failed");
  }
  const at = module._sk_data_bytes(encoded);
  const bytes = module.HEAPU8.slice(at, at + module._sk_data_size(encoded));
  module._sk_data_unref(encoded);
  return bytes;
};

export const toBase64 = (bytes: Uint8Array) => {
  // By chunks: a call takes a limited number of arguments.
  const chunk = 0x8000;
  let binary = "";
  for (let i = 0; i < bytes.length; i += chunk) {
    binary += String.fromCharCode(...bytes.subarray(i, i + chunk));
  }
  return btoa(binary);
};

/**
 * What the tests do with encoded images that the web API does not do
 * synchronously: decode and encode them with skia-wasm's own codecs.
 */
import type { SkImage } from "../skia/types";
import { SkiaDecodeError, SkiaValidationError } from "../skia/types/Errors";
import { HostObject, WebContext } from "../skia/wasm/Host";
import { JsiSkImage, readImagePixels } from "../skia/wasm/JsiSkImage";
import { JsiSkImageFactory } from "../skia/wasm/JsiSkImageFactory";
import { JsiSkData } from "../skia/wasm/JsiSkData";

let context: WebContext | undefined;
const ctx = () => {
  if (!context || context.sk !== global.SkiaWasm) {
    context = new WebContext(global.SkiaWasm);
  }
  return context;
};

/** Decodes a PNG, JPEG, GIF or WebP file into an image on the GPU. */
export const decodeImage = (bytes: Uint8Array): SkImage => {
  const c = ctx();
  const { module } = c;
  const pointer = module._malloc(bytes.length);
  module.HEAPU8.set(bytes, pointer);
  const handle = module._sk_image_decode(pointer, bytes.length);
  module._free(pointer);
  return new JsiSkImage(c, c.check(handle, "The image could not be decoded"));
};

/**
 * The tests are written to run on a device too, where an image travels back
 * encoded (`encodeToBase64()` in `surface.eval()`). On the web, encoding is
 * not available yet: in the tests only, images encode and decode with
 * skia-wasm's own codecs, as they would on a device.
 */
export const installTestEncoder = () => {
  const factory = JsiSkImageFactory.prototype as unknown as {
    MakeFromEncoded(data: JsiSkData): SkImage;
  };
  // As on native: a SkiaDecodeError for bytes that are not an image.
  factory.MakeFromEncoded = (data: JsiSkData) => {
    try {
      return decodeImage(JsiSkData.fromValue(data));
    } catch {
      throw new SkiaDecodeError(
        "Image.MakeFromEncoded: the data is not an image format Skia can decode",
        "image"
      );
    }
  };
  const proto = JsiSkImage.prototype as unknown as {
    encodeToBytes(fmt?: number, quality?: number): Promise<Uint8Array>;
    encodeToBase64(fmt?: number, quality?: number): Promise<string>;
  };
  proto.encodeToBytes = async function (
    this: JsiSkImage,
    fmt?: number,
    quality?: number
  ) {
    // skia-wasm's sk_encode: 0 PNG, 1 JPEG, 2 WebP. As on native, another
    // format rejects with a SkiaValidationError.
    const formats: Record<number, number> = { 3: 1, 4: 0, 6: 2 };
    if (fmt !== undefined && formats[fmt] === undefined) {
      throw new SkiaValidationError(
        "encodeToBytes: the format must be ImageFormat.PNG, ImageFormat.JPEG or ImageFormat.WEBP"
      );
    }
    const c = ctx();
    const { module } = c;
    const { width, height, data } = await readImagePixels(
      c,
      HostObject.fromValue(this)
    );
    const format = fmt === undefined ? 0 : formats[fmt];
    const pixels = module._malloc(data.length);
    module.HEAPU8.set(data, pixels);
    const encoded = module._sk_encode(
      pixels,
      width,
      height,
      format,
      quality ?? 100
    );
    module._free(pixels);
    c.check(encoded, "The image could not be encoded");
    const bytes = module._sk_data_bytes(encoded);
    const result = module.HEAPU8.slice(
      bytes,
      bytes + module._sk_data_size(encoded)
    );
    module._sk_data_unref(encoded);
    return result;
  };
  proto.encodeToBase64 = async function (
    this: JsiSkImage,
    fmt?: number,
    quality?: number
  ) {
    const bytes = await proto.encodeToBytes.call(this, fmt, quality);
    return Buffer.from(bytes).toString("base64");
  };
};

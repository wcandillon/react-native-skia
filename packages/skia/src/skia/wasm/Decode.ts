/**
 * Decoding on the web, with the browser's own decoders: createImageBitmap()
 * for an image and WebCodecs' ImageDecoder for the frames of an animated
 * image. Both decode off the JS thread; the pixels are then copied to a
 * texture of the device that Skia draws with.
 */
import { SkiaValidationError } from "../types/Errors";

import type { WebContext } from "./Host";
import { JsiSkImage } from "./JsiSkImage";
import { createImageTexture } from "./Textures";

/** Whether the browser's image decoders are there (not in Node). */
export const canDecodeImages = () => typeof createImageBitmap === "function";

export const canDecodeAnimatedImages = () => typeof ImageDecoder === "function";

const startsWith = (bytes: Uint8Array, offset: number, ascii: string) => {
  for (let i = 0; i < ascii.length; i++) {
    if (bytes[offset + i] !== ascii.charCodeAt(i)) {
      return false;
    }
  }
  return true;
};

/**
 * The MIME type of encoded image bytes, from their signature, as
 * ImageDecoder requires one. Null when the format is not one it decodes.
 */
export const imageType = (bytes: Uint8Array) => {
  if (startsWith(bytes, 0, "GIF8")) {
    return "image/gif";
  }
  if (startsWith(bytes, 0, "\x89PNG")) {
    return "image/png";
  }
  if (startsWith(bytes, 0, "RIFF") && startsWith(bytes, 8, "WEBP")) {
    return "image/webp";
  }
  if (bytes[0] === 0xff && bytes[1] === 0xd8) {
    return "image/jpeg";
  }
  if (startsWith(bytes, 4, "ftypavif") || startsWith(bytes, 4, "ftypavis")) {
    return "image/avif";
  }
  return null;
};

/** A texture of the device with the pixels of a decoded image or frame. */
export const textureFrom = (
  ctx: WebContext,
  source: ImageBitmap | VideoFrame,
  width: number,
  height: number
) => {
  const texture = createImageTexture(ctx, width, height);
  ctx.device.queue.copyExternalImageToTexture(
    { source },
    // sk_image_from_texture wraps the texture as premultiplied.
    { texture, premultipliedAlpha: true },
    [width, height]
  );
  return texture;
};

/** An image that shares `texture`, which it keeps alive. */
export const imageOf = (ctx: WebContext, texture: GPUTexture) => {
  const { module } = ctx;
  return new JsiSkImage(
    ctx,
    ctx.check(
      module._sk_image_from_texture(module.WebGPU.importJsTexture(texture), 0)
    )
  );
};

/**
 * Decodes an image with createImageBitmap() into a texture; null when it
 * cannot.
 */
export const decodeImage = async (ctx: WebContext, bytes: Uint8Array) => {
  let bitmap: ImageBitmap;
  try {
    // A copy: the bytes may be a view of memory that changes.
    bitmap = await createImageBitmap(new Blob([bytes.slice()]));
  } catch {
    return null;
  }
  try {
    return textureFrom(ctx, bitmap, bitmap.width, bitmap.height);
  } finally {
    bitmap.close();
  }
};

export interface DecodedFrame {
  texture: GPUTexture;
  /** In milliseconds. */
  duration: number;
}

export interface DecodedAnimation {
  frames: DecodedFrame[];
  /** How many times the animation plays after the first: Infinity to loop. */
  repetitionCount: number;
}

/**
 * Decodes every frame of an animated image with ImageDecoder; null when it
 * cannot. A still image is an animation of one frame.
 */
export const decodeAnimation = async (
  ctx: WebContext,
  bytes: Uint8Array
): Promise<DecodedAnimation | null> => {
  const type = imageType(bytes);
  if (type === null || !(await ImageDecoder.isTypeSupported(type))) {
    return null;
  }
  const frames: DecodedFrame[] = [];
  let decoder: ImageDecoder | null = null;
  try {
    decoder = new ImageDecoder({ data: bytes.slice(), type });
    await decoder.tracks.ready;
    const track = decoder.tracks.selectedTrack;
    if (!track) {
      return null;
    }
    // The frame count of a GIF is known once all its bytes are read.
    await decoder.completed;
    for (let frameIndex = 0; frameIndex < track.frameCount; frameIndex++) {
      const { image } = await decoder.decode({ frameIndex });
      try {
        frames.push({
          texture: textureFrom(
            ctx,
            image,
            image.displayWidth,
            image.displayHeight
          ),
          duration: (image.duration ?? 0) / 1000,
        });
      } finally {
        image.close();
      }
    }
    return frames.length === 0
      ? null
      : { frames, repetitionCount: track.repetitionCount };
  } catch (e) {
    frames.forEach(({ texture }) => texture.destroy());
    // Too large for a texture, which is not a failure to decode.
    if (e instanceof SkiaValidationError) {
      throw e;
    }
    return null;
  } finally {
    decoder?.close();
  }
};

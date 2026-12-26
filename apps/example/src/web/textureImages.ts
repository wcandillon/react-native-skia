/// <reference types="@webgpu/types" />
// On the web, React Native Skia does not decode images (yet): an image comes
// from a GPUTexture. The browser decodes the file, the image is copied into a
// texture of the device Skia draws with (index.web.js passes it to
// LoadSkiaWeb), and Skia wraps the texture.
import { useEffect, useState } from "react";
import type { DataModule, SkImage } from "react-native-skia";
import { Skia } from "react-native-skia";
import { Platform } from "react-native-skia/src/Platform";

declare global {
  var skiaDevice: GPUDevice;
}

export const loadTextureImage = async (source: DataModule | string) => {
  const uri =
    typeof source === "string" ? source : Platform.resolveAsset(source);
  const response = await fetch(uri);
  const bitmap = await createImageBitmap(await response.blob());
  const device = globalThis.skiaDevice;
  const texture = device.createTexture({
    size: [bitmap.width, bitmap.height],
    format: "rgba8unorm",
    usage:
      GPUTextureUsage.TEXTURE_BINDING |
      GPUTextureUsage.COPY_DST |
      GPUTextureUsage.RENDER_ATTACHMENT,
  });
  device.queue.copyExternalImageToTexture(
    { source: bitmap },
    { texture, premultipliedAlpha: true },
    [bitmap.width, bitmap.height]
  );
  bitmap.close();
  return Skia.Image.MakeFromGPUTexture(
    texture as unknown as Parameters<typeof Skia.Image.MakeFromGPUTexture>[0]
  );
};

export const useTextureImage = (
  source: DataModule | string,
  onError?: (error: Error) => void
) => {
  const [image, setImage] = useState<SkImage | null>(null);
  useEffect(() => {
    let cancelled = false;
    loadTextureImage(source).then(
      (result) => {
        if (!cancelled) {
          setImage(result);
        }
      },
      (error: Error) => onError?.(error)
    );
    return () => {
      cancelled = true;
    };
  }, [source, onError]);
  return image;
};

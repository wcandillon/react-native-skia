import { Skia } from "../Skia";
import type { DataSourceParam, SkData } from "../types";

import { loadData, useLoading } from "./Data";

const identity = (data: SkData) => data;

/**
 * Loads an image and decodes it off the JS thread (see
 * `Skia.Image.MakeFromEncodedAsync`). Resolves to a raster image: drawing it
 * uploads it to the GPU on the first frame that draws it, once, shared by
 * every canvas (see `makeTextureImage()` to upload it beforehand), and
 * reading its pixels is a CPU operation. Resolves to null for a null source,
 * rejects when the image cannot be loaded, or decoded (a SkiaDecodeError).
 */
export const loadImage = async (source: DataSourceParam) => {
  const encoded = await loadData(source, identity);
  if (encoded === null) {
    return null;
  }
  return Skia.Image.MakeFromEncodedAsync(encoded);
};

/**
 * Returns a Skia Image object, decoded off the JS thread (see `loadImage`).
 * Null until loaded, or when loading fails: `onError` is then called with
 * the error (a `SkiaDecodeError` for bytes that are not an image), or the
 * error is logged when there is no `onError`.
 * */
export const useImage = (
  source: DataSourceParam,
  onError?: (err: Error) => void
) => useLoading(source, () => loadImage(source), onError);

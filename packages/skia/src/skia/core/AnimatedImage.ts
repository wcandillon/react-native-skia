import { Skia } from "../Skia";
import type { DataSourceParam, SkData } from "../types";

import { loadData, useLoading } from "./Data";

const identity = (data: SkData) => data;

/**
 * Loads an animated image and decodes it off the JS thread, its first frame
 * included (see `Skia.AnimatedImage.MakeFromEncodedAsync`). Resolves to null
 * for a null source, rejects when the image cannot be loaded, or decoded (a
 * SkiaDecodeError).
 */
export const loadAnimatedImage = async (source: DataSourceParam) => {
  const encoded = await loadData(source, identity);
  if (encoded === null) {
    return null;
  }
  return Skia.AnimatedImage.MakeFromEncodedAsync(encoded);
};

/**
 * Returns a Skia Animated Image object, decoded off the JS thread (see
 * `loadAnimatedImage`). Null until loaded, or when loading fails: `onError`
 * is then called.
 * */
export const useAnimatedImage = (
  source: DataSourceParam,
  onError?: (err: Error) => void
) => useLoading(source, () => loadAnimatedImage(source), onError);

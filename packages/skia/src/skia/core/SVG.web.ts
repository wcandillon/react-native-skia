import { Skia } from "../Skia";
import type { DataSourceParam } from "../types";
import { Platform } from "../../Platform";

import { useLoading } from "./Data";

const loadSVG = async (source: DataSourceParam) => {
  if (source === null || source === undefined) {
    return null;
  }
  if (source instanceof Uint8Array) {
    throw new Error(
      `Invalid svg data source. Make sure that the source resolves to a string. Got: ${source}`
    );
  }
  const src =
    typeof source === "string" ? source : Platform.resolveAsset(source);
  const result = await fetch(src);
  return Skia.SVG.MakeFromString(await result.text());
};

export const useSVG = (
  source: DataSourceParam,
  onError?: (err: Error) => void
) => useLoading(source, () => loadSVG(source), onError);

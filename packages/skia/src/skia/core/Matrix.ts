import { Skia } from "../Skia";
import type { Transforms3D } from "../types";
import { processTransform } from "../types";

export const processTransform2D = (transforms: Transforms3D) => {
  "worklet";
  return processTransform(Skia.Matrix(), transforms);
};

import type { FrameInfo, SharedValue } from "react-native-reanimated";

import { useAnimatedImage } from "../../skia/core/AnimatedImage";
import type { DataSourceParam, SkImage } from "../../skia/types";

import Rea from "./ReanimatedProxy";

const DEFAULT_FRAME_DURATION = 60;

export const useAnimatedImageValue = (
  source: DataSourceParam,
  paused?: SharedValue<boolean>
) => {
  const defaultPaused = Rea.useSharedValue(false);
  const isPaused = paused ?? defaultPaused;
  const currentFrame = Rea.useSharedValue<null | SkImage>(null);
  const lastTimestamp = Rea.useSharedValue(-1);
  const animatedImage = useAnimatedImage(source, (err) => {
    console.error(err);
    throw new Error(`Could not load animated image - got '${err.message}'`);
  });

  Rea.useFrameCallback((frameInfo: FrameInfo) => {
    if (!animatedImage) {
      currentFrame.value = null;
      return;
    }
    // The first frame is decoded with the image: there is nothing to wait for.
    const isFirstFrame = lastTimestamp.value === -1;
    if (isPaused.value && !isFirstFrame) {
      return;
    }
    const { timestamp } = frameInfo;
    if (!isFirstFrame) {
      // Each frame has its own duration, negative once the animation is over
      const frameDuration = animatedImage.currentFrameDuration();
      const elapsed = timestamp - lastTimestamp.value;
      if (
        frameDuration < 0 ||
        elapsed < (frameDuration || DEFAULT_FRAME_DURATION)
      ) {
        return;
      }
      animatedImage.decodeNextFrame();
    }

    // Update the current frame
    const oldFrame = currentFrame.value;
    currentFrame.value = animatedImage.getCurrentFrame();
    if (oldFrame) {
      oldFrame.dispose();
    }

    // Update the last timestamp
    lastTimestamp.value = timestamp;
  });
  return currentFrame;
};

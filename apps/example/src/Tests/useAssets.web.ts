import { useTypeface } from "react-native-skia";
import { useSharedValue } from "react-native-reanimated";

import { useTextureImage } from "../web/textureImages";
import { useCallback, useEffect, useState } from "react";

// The web version of useAssets.ts: images come from GPU textures (see
// web/textureImages.ts).
const SkiaLogo = require("./assets/skia_logo.png");
const SkiaLogoJpeg = require("./assets/skia_logo_jpeg.jpg");

const NotoColorEmojiSrc = require("./assets/NotoColorEmoji.ttf");

export const useAssets = () => {
  const [error, setError] = useState<Error | null>(null);
  const errorHandler = useCallback((e: Error) => setError(e), []);
  const mask = useTextureImage(require("./assets/mask.png"), errorHandler);
  const osloImage = useTextureImage(
    require("./assets/oslo.jpg"),
    errorHandler
  );
  const oslo = useSharedValue(osloImage);
  useEffect(() => {
    oslo.value = osloImage;
  }, [oslo, osloImage]);
  const skiaLogoJpeg = useTextureImage(SkiaLogoJpeg, errorHandler);
  const skiaLogoPng = useTextureImage(SkiaLogo, errorHandler);
  const RobotoMedium = useTypeface(
    require("./assets/Roboto-Medium.ttf"),
    errorHandler
  );
  const NotoColorEmoji = useTypeface(NotoColorEmojiSrc, errorHandler);
  const UberMoveMediumMono = useTypeface(
    require("./assets/UberMove-Medium_mono.ttf"),
    errorHandler
  );
  const NotoSansSCRegular = useTypeface(
    require("./assets/NotoSansSC-Regular.otf"),
    errorHandler
  );
  const DinMedium = useTypeface(
    require("./assets/DIN-Medium.ttf"),
    errorHandler
  );
  const Amiri = useTypeface(
    require("./assets/Amiri-Regular.ttf"),
    errorHandler
  );
  if (error) {
    throw new Error("Failed to load assets: " + error.message);
  }
  if (
    !RobotoMedium ||
    !osloImage ||
    !NotoColorEmoji ||
    !NotoSansSCRegular ||
    !UberMoveMediumMono ||
    !DinMedium ||
    !Amiri ||
    !skiaLogoJpeg ||
    !skiaLogoPng ||
    !mask
  ) {
    return null;
  }
  return {
    RobotoMedium,
    NotoColorEmoji,
    NotoSansSCRegular,
    UberMoveMediumMono,
    DinMedium,
    Amiri,
    oslo,
    skiaLogoJpeg,
    skiaLogoPng,
    mask,
  };
};

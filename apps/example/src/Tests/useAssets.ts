import { useImage, useImageAsTexture, useTypeface } from "react-native-skia";
import { useCallback, useState } from "react";
import { Platform } from "react-native";

// The test images are the PNG copies that the test suite decodes with pngjs
// (see decodePNG in packages/skia/src/__tests__/setup.ts), so that the device
// draws the same pixels as the references: oslo is the 1024 px copy of the
// photo, and skiaLogoJpeg the PNG copy of the JPEG logo.
const SkiaLogo = require("./assets/skia_logo.png");
const SkiaLogoJpeg = require("./assets/skia_logo_jpeg.png");

// CoreText cannot load this NotoColorEmoji font; use Roboto on Apple platforms.
const NotoColorEmojiSrc =
  Platform.OS === "ios" || Platform.OS === "macos"
    ? require("./assets/Roboto-Medium.ttf")
    : require("./assets/NotoColorEmoji.ttf");

export const useAssets = () => {
  const [error, setError] = useState<Error | null>(null);
  const errorHandler = useCallback((e: Error) => setError(e), []);
  const mask = useImage(require("./assets/mask.png"), errorHandler);
  const oslo = useImageAsTexture(require("./assets/oslo.png"));
  const skiaLogoJpeg = useImage(SkiaLogoJpeg, errorHandler);
  const skiaLogoPng = useImage(SkiaLogo, errorHandler);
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
    !oslo ||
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

import type { Skia as SkiaWasm } from "skia-wasm";

import { JsiSkApi } from "../skia/web";
import { JsiSkImage } from "../skia/web/JsiSkImage";

// eslint-disable-next-line @typescript-eslint/no-explicit-any
const Noop: () => any = () => undefined;
const NoopValue = () => ({ current: 0 });
const NoopSharedValue = () => ({ value: 0 });

/** `sk` is skia-wasm, loaded by jestEnv.js on Dawn's bindings for Node. */
export const Mock = (sk: SkiaWasm) => {
  // eslint-disable-next-line @typescript-eslint/ban-ts-comment
  // @ts-ignore
  global.SkiaApi = JsiSkApi(sk);
  // eslint-disable-next-line @typescript-eslint/ban-ts-comment
  // @ts-ignore
  const Skia = global.SkiaApi;
  return {
    Skia,
    ...require("../renderer/components"),
    ...require("../skia"),
    ...require("../animation"),
    ...require("../dom/types"),
    ...require("../dom/nodes"),
    Canvas: require("react-native").View,
    getPreferredHighBitDepthCanvasFormat: () => "rgba16float",
    SkiaGraphiteView: require("react-native").View,
    JsiSkImage: JsiSkImage,
    drawAsPicture: Noop,
    drawAsImage: Noop,
    drawAsImageFromPicture: Noop,
    useCanvasRef: NoopValue,
    useCanvasSize: () => ({
      size: {
        width: 0,
        height: 0,
      },
      onLayout: Noop,
    }),
    // Skia Animations
    useValue: NoopValue,
    useComputedValue: NoopValue,
    useTiming: NoopValue,
    useLoop: NoopValue,
    useSpring: NoopValue,
    useClockValue: NoopValue,
    useValueEffect: Noop,
    // Reanimated hooks
    isOnMainThread: () => true,
    useClock: NoopSharedValue,
    usePathInterpolation: NoopSharedValue,
    useImageAsTexture: NoopSharedValue,
    useTextureValue: NoopSharedValue,
    useTextureValueFromPicture: NoopSharedValue,
    useRSXformBuffer: NoopSharedValue,
    usePointBuffer: NoopSharedValue,
    useColorBuffer: NoopSharedValue,
    useRectBuffer: NoopSharedValue,
    useBuffer: NoopSharedValue,
    useRawData: Noop,
    useData: Noop,
    useFont: () => Skia.Font(undefined, 0),
    useFonts: Noop,
    useTypeface: () => null,
    useImage: () => null,
    useSVG: () => null,
  };
};

import type { Skia as SkiaWasm } from "skia-wasm";

import type {
  JSIRecorder,
  JSICanvasStore,
  ShapeBlobOptions,
  SkContourMeasureIter,
  SkGPULostInfo,
  Skia,
  SkPath,
  SkRect,
  SkRuntimeEffect,
  SkTypeface,
} from "../types";
import { Color } from "../web/JsiSkColor";

import { JsiSkPoint } from "./JsiSkPoint";
import { JsiSkPaint } from "./JsiSkPaint";
import { JsiSkRect } from "./JsiSkRect";
import { JsiSkSurfaceFactory } from "./JsiSkSurfaceFactory";
import { JsiSkRRect } from "./JsiSkRRect";
import { JsiSkRSXform } from "./JsiSkRSXform";
import { JsiSkContourMeasureIter } from "./JsiSkContourMeasureIter";
import { JsiSkPictureRecorder } from "./JsiSkPictureRecorder";
import { JsiSkPictureFactory } from "./JsiSkPictureFactory";
import { JsiSkPathFactory } from "./JsiSkPathFactory";
import { JsiSkPathBuilderFactory } from "./JsiSkPathBuilderFactory";
import { JsiSkMatrix } from "./JsiSkMatrix";
import { JsiSkColorFilterFactory } from "./JsiSkColorFilterFactory";
import { JsiSkTypefaceFactory } from "./JsiSkTypefaceFactory";
import { JsiSkMaskFilterFactory } from "./JsiSkMaskFilterFactory";
import { JsiSkRuntimeEffectFactory } from "./JsiSkRuntimeEffectFactory";
import { JsiSkImageFilterFactory } from "./JsiSkImageFilterFactory";
import { JsiSkShaderFactory } from "./JsiSkShaderFactory";
import { JsiSkPathEffectFactory } from "./JsiSkPathEffectFactory";
import { JsiSkDataFactory } from "./JsiSkDataFactory";
import { JsiSkImageFactory } from "./JsiSkImageFactory";
import { JsiSkSVGFactory } from "./JsiSkSVGFactory";
import { JsiSkTextBlobFactory } from "./JsiSkTextBlobFactory";
import { JsiSkFont } from "./JsiSkFont";
import { MakeVertices } from "./JsiSkVerticesFactory";
import { JsiSkShapeBlob } from "./JsiSkShapeBlob";
import { JsiSkTypefaceFontProviderFactory } from "./JsiSkTypefaceFontProviderFactory";
import { JsiSkFontMgrFactory } from "./JsiSkFontMgrFactory";
import { JsiSkAnimatedImageFactory } from "./JsiSkAnimatedImageFactory";
import { JsiSkParagraphBuilderFactory } from "./JsiSkParagraphBuilderFactory";
import { WebContext, throwNotImplementedOnRNWeb } from "./Host";
import { JsiSkRuntimeShaderBuilder } from "./JsiSkRuntimeShaderBuilder";
import { JsiSkottieFactory } from "./JsiSkottieFactory";

export const JsiSkApi = (
  sk: SkiaWasm,
  { codecs = false }: { codecs?: boolean } = {}
): Skia => {
  const ctx = new WebContext(sk, codecs);
  // `sk` is missing in a server render.
  const cpu = sk?.backend === "cpu";
  const device = cpu ? undefined : sk?.device;
  return {
    Point: (x: number, y: number) => new JsiSkPoint(ctx, x, y),
    RuntimeShaderBuilder: (effect: SkRuntimeEffect) =>
      new JsiSkRuntimeShaderBuilder(ctx, effect),
    RRectXY: (rect: SkRect, rx: number, ry: number) =>
      new JsiSkRRect(ctx, rect, rx, ry),
    RSXform: (scos: number, ssin: number, tx: number, ty: number) =>
      new JsiSkRSXform(ctx, scos, ssin, tx, ty),
    RSXformFromRadians: (
      scale: number,
      r: number,
      tx: number,
      ty: number,
      px: number,
      py: number
    ) => {
      const s = Math.sin(r) * scale;
      const c = Math.cos(r) * scale;
      return new JsiSkRSXform(
        ctx,
        c,
        s,
        tx - c * px + s * py,
        ty - s * px - c * py
      );
    },
    Color,
    ContourMeasureIter: (
      path: SkPath,
      forceClosed: boolean,
      resScale: number
    ): SkContourMeasureIter =>
      JsiSkContourMeasureIter.make(ctx, path, forceClosed, resScale),
    Paint: () => JsiSkPaint.make(ctx),
    PictureRecorder: () => new JsiSkPictureRecorder(ctx),
    Picture: new JsiSkPictureFactory(ctx),
    Path: new JsiSkPathFactory(ctx),
    PathBuilder: new JsiSkPathBuilderFactory(ctx),
    Matrix: (matrix?: readonly number[]) => new JsiSkMatrix(ctx, matrix),
    ColorFilter: new JsiSkColorFilterFactory(ctx),
    Font: (typeface?: SkTypeface, size?: number) =>
      JsiSkFont.make(ctx, typeface, size),
    Typeface: new JsiSkTypefaceFactory(ctx),
    MaskFilter: new JsiSkMaskFilterFactory(ctx),
    RuntimeEffect: new JsiSkRuntimeEffectFactory(ctx),
    ImageFilter: new JsiSkImageFilterFactory(ctx),
    Shader: new JsiSkShaderFactory(ctx),
    PathEffect: new JsiSkPathEffectFactory(ctx),
    MakeVertices: MakeVertices.bind(null, ctx),
    Data: new JsiSkDataFactory(ctx),
    Image: new JsiSkImageFactory(ctx),
    AnimatedImage: new JsiSkAnimatedImageFactory(ctx),
    SVG: new JsiSkSVGFactory(ctx),
    TextBlob: new JsiSkTextBlobFactory(ctx),
    ShapeBlob: (options?: ShapeBlobOptions) => new JsiSkShapeBlob(ctx, options),
    XYWHRect: (x: number, y: number, width: number, height: number) =>
      new JsiSkRect(ctx, x, y, width, height),
    Surface: new JsiSkSurfaceFactory(ctx),
    TypefaceFontProvider: new JsiSkTypefaceFontProviderFactory(ctx),
    FontMgr: new JsiSkFontMgrFactory(ctx),
    ParagraphBuilder: new JsiSkParagraphBuilderFactory(ctx),
    Skottie: new JsiSkottieFactory(ctx),
    // The web records with the JS recorder (sksg/Recorder).
    CanvasStore: () => throwNotImplementedOnRNWeb<JSICanvasStore>(),
    Recorder: () => throwNotImplementedOnRNWeb<JSIRecorder>(),
    // Graphite keeps its caches within its own budget.
    purgeGPUResources: () => {},
    setGPUBudgets: () => {},
    getGPUMemory: () => ({
      context: { bytes: 0, budget: 0 },
      recorders: { bytes: 0, budget: 0 },
      imageCache: { bytes: 0, budget: 0 },
    }),
    // No GPU error is collected on the web.
    getGPUErrors: () => [],
    getGPUCapabilities: () => null,
    getNativeDevice: () => {
      throw new Error(
        "On the web, Skia draws with the GPUDevice given to LoadSkiaWeb()."
      );
    },
    gpu: {
      isAvailable: !cpu,
      backend: cpu ? "" : "WebGPU",
      vendor: device?.adapterInfo?.vendor ?? "",
      architecture: device?.adapterInfo?.architecture ?? "",
      device: device?.adapterInfo?.device ?? "",
      description: device?.adapterInfo?.description ?? "",
      isFallbackAdapter: device?.adapterInfo?.isFallbackAdapter ?? false,
      featureLevel: "",
      error: cpu ? "Skia draws on the CPU" : null,
      lost: (device?.lost ?? new Promise<never>(() => {})).then(
        (info): SkGPULostInfo => ({
          reason: info.reason ?? "unknown",
          message: info.message,
        })
      ),
      get foreground() {
        return (
          typeof document === "undefined" ||
          document.visibilityState !== "hidden"
        );
      },
    },
  };
};

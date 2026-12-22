import type { ImageFilterFactory } from "./ImageFilter";
import type { PathFactory, PathBuilderFactory } from "./Path";
import type { ColorFilterFactory } from "./ColorFilter";
import type { SkFont, FontMgrFactory } from "./Font";
import type { SkTypeface, TypefaceFactory } from "./Typeface";
import type { ImageFactory } from "./Image";
import type { MaskFilterFactory } from "./MaskFilter";
import type { SkPaint } from "./Paint";
import type { SkHostRect, SkRect } from "./Rect";
import type { SkRRect } from "./RRect";
import type {
  RuntimeEffectFactory,
  SkRuntimeEffect,
  SkRuntimeShaderBuilder,
} from "./RuntimeEffect";
import type { ShaderFactory } from "./Shader";
import type { SkMatrix } from "./Matrix";
import type { PathEffectFactory } from "./PathEffect";
import type { SkPoint } from "./Point";
import type { SkVertices, VertexMode } from "./Vertices/Vertices";
import type { DataFactory } from "./Data";
import type { SVGFactory } from "./SVG";
import type { TextBlobFactory } from "./TextBlob";
import type { ShapeBlobOptions, SkShapeBlob } from "./ShapeBlob";
import type { SurfaceFactory } from "./Surface";
import type { SkRSXform } from "./RSXform";
import type { SkPath } from "./Path/Path";
import type { SkContourMeasureIter } from "./ContourMeasure";
import type { PictureFactory, SkPictureRecorder } from "./Picture";
import type { Color, SkColor } from "./Color";
import type { TypefaceFontProviderFactory } from "./Paragraph/TypefaceFontProviderFactory";
import type { AnimatedImageFactory } from "./AnimatedImage";
import type { ParagraphBuilderFactory } from "./Paragraph/ParagraphBuilder";
import type { JSIRecorder, JSIValueStore } from "./Recorder";
import type { SkottieFactory } from "./Skottie";

/**
 * Why the GPU device was lost (see `SkGPUInfo.lost`).
 */
export interface SkGPULostInfo {
  /**
   * In the terms of WebGPU's GPUDeviceLostReason: "unknown" for a loss React
   * Native Skia did not cause (a driver reset, the GPU out of memory, GPU
   * work refused while the app was in the background on iOS).
   */
  readonly reason: string;
  /** The graphics driver's account of the loss. */
  readonly message: string;
}

/**
 * The GPU Skia renders with, probed once, the first time something needs
 * it (a canvas, a GPU call, or reading this property). On Android Skia
 * renders with Vulkan (1.1 or later), on iOS with Metal. When the device has
 * none, `isAvailable` is false and `error` says why: every `Canvas` stays
 * blank, CPU work (paths, decoding, encoding, raster images) still runs, and
 * the APIs that need the GPU (offscreen surfaces, snapshots, texture images)
 * throw a `SkiaGPUUnavailableError` with the same message. The library's Android manifest
 * declares Vulkan 1.1 as a required feature, so the Play Store does not
 * serve the app to such devices unless the app removes that declaration and
 * handles them itself with this flag.
 *
 * The GPU device can be lost while the app runs: a driver reset, the GPU
 * out of memory, GPU work refused while the app was in the background on
 * iOS. React Native Skia then replaces it with a new device, and `lost`
 * resolves once it has. Canvases render again on their own. Everything made
 * on the lost device is gone for good, though safe to use (it draws
 * nothing, and reading it back rejects with an `AbortError`): offscreen
 * surfaces and the images taken from them, texture images
 * (`makeTextureImage`, `MakeFromGPUTexture`), snapshots of views, and the
 * device `Skia.getNativeDevice()` returned, which WebGPU code imports again.
 * Like a lost WebGPU device's, the GPU factories do not throw while the
 * device is lost: what they make meanwhile is dead the same way. An app that
 * keeps such objects makes them again when `lost` resolves, or with the
 * `useGPU` hook in React. `isAvailable` is false
 * between the loss and the replacement, and stays false, with `error` saying
 * why, if no replacement could be made.
 */
export interface SkGPUInfo {
  /** Whether Skia can render on this device, right now. */
  readonly isAvailable: boolean;
  /** "Vulkan", "Metal" or "WebGL"; empty when unavailable. */
  readonly backend: string;
  /** The adapter in the terms of WebGPU's GPUAdapterInfo (native only). */
  readonly vendor: string;
  readonly architecture: string;
  readonly device: string;
  readonly description: string;
  /**
   * Whether the adapter is a software one, which renders on the CPU (native
   * only), as GPUAdapterInfo's member of the same name tells: an emulator
   * without GPU acceleration. Skia renders, slowly, and what it measures
   * there says nothing of a real device.
   */
  readonly isFallbackAdapter: boolean;
  /**
   * The WebGPU feature level Skia renders at (native only): "core", or
   * "compatibility" on a device whose driver falls short of a WebGPU core
   * requirement but meets the compatibility ones (Skia asks for core first
   * and for compatibility only when the device has no core adapter). Empty
   * on the web and when no device was created. The device
   * `Skia.getNativeDevice()` returns runs at the same level.
   */
  readonly featureLevel: "core" | "compatibility" | "";
  /** Why the GPU is unavailable; null when it is. */
  readonly error: string | null;
  /**
   * Resolves once the device this describes is lost and React Native Skia
   * has tried to replace it: `Skia.gpu` then describes the new device, or
   * why there is none. The same promise for every read while the device is
   * in use, like WebGPU's `GPUDevice.lost`; read `Skia.gpu` again to await
   * the next loss. Never resolves on the web.
   */
  readonly lost: Promise<SkGPULostInfo>;
  /**
   * Whether the app is in the foreground and active, where the GPU work it
   * submits runs: false from the moment the app starts to resign active (a
   * lock, a swipe home, an incoming call) until it is active again. iOS
   * refuses GPU work from an app in the background; a frame callback or a
   * player reads this to skip its work meanwhile. On Android, whether the
   * host activity is resumed; on the web, whether the document is visible.
   */
  readonly foreground: boolean;
}

/** A JSON-serializable snapshot of the adapter and device Skia renders with. */
export interface SkGPUCapabilities {
  /** What the selected adapter supports, including optional features. */
  readonly adapter: {
    readonly vendor: string;
    readonly architecture: string;
    readonly device: string;
    readonly description: string;
    readonly backend: string;
    readonly type: "discrete GPU" | "integrated GPU" | "CPU" | "unknown";
    readonly isFallbackAdapter: boolean;
    readonly vendorID: number;
    readonly deviceID: number;
    /** Raw Vulkan driver version, in the vendor's encoding, when available. */
    readonly vkDriverVersion: number | null;
    readonly subgroupMinSize: number;
    readonly subgroupMaxSize: number;
    /** Size in bytes and Dawn's HeapProperty bit mask. Empty when unavailable. */
    readonly memoryHeaps: { size: number; properties: number }[];
    /** Sorted WebGPU and Dawn feature names. */
    readonly features: string[];
    /** WebGPU and Dawn limits by name. Undefined limits are omitted. */
    readonly limits: Record<string, number>;
  };
  /** What Skia and WebGPU code sharing its device can actually use. */
  readonly device: {
    readonly featureLevel: "core" | "compatibility";
    readonly features: string[];
    readonly limits: Record<string, number>;
  };
}

/**
 * The GPU memory budgets of `Skia.setGPUBudgets()`, in bytes: how much
 * memory each cache keeps for reuse before it frees what was used least
 * recently. A budget left out stays as it is. `Infinity` means no limit.
 */
export interface SkGPUBudgets {
  /**
   * The Graphite context's cache: what the GPU work of every canvas shares.
   * Graphite's default is 256 MB.
   */
  context?: number;
  /**
   * The cache of each drawing recorder: its scratch textures, buffers and
   * glyph atlases. A recorder belongs to a thread that records, such as a
   * render thread, the JS thread or a worklet runtime; each offscreen surface
   * has one too, whose budget is sized from its pixels and capped by this
   * one. Graphite's default is 256 MB.
   */
  recorder?: number;
  /**
   * The cache of the GPU textures uploaded for CPU images, shared by every
   * canvas. 128 MB by default.
   */
  imageCache?: number;
}

/**
 * What a GPU memory cache holds and its budget, in bytes. `bytes` counts
 * what is in use too (the textures of a live offscreen surface, what the GPU
 * is still running), so it can exceed the budget: a lowered budget only frees
 * what nothing uses.
 */
export interface SkGPUMemoryUsage {
  readonly bytes: number;
  readonly budget: number;
}

/** What `Skia.getGPUMemory()` returns. */
export interface SkGPUMemory {
  readonly context: SkGPUMemoryUsage;
  /** Summed over the live drawing recorders, budgets included. */
  readonly recorders: SkGPUMemoryUsage;
  readonly imageCache: SkGPUMemoryUsage;
}

/**
 * A GPU error, as `Skia.getGPUErrors()` lists them: what the GPU device
 * reports outside of an error scope, an uncaptured error in WebGPU's terms.
 */
export interface SkGPUError {
  /**
   * The rank of the entry among those of the process, from 1. An app that
   * reads now and then tells the new entries by it, and how many it missed
   * when ranks are skipped.
   */
  readonly id: number;
  /**
   * What went wrong, as WebGPU names it: a call that is not valid
   * ("validation"), the GPU out of memory ("out-of-memory") or a failure of
   * the driver ("internal").
   */
  readonly type: "validation" | "out-of-memory" | "internal" | "unknown";
  /** The message of the GPU device, cut to 4096 bytes. */
  readonly message: string;
  /**
   * How many times in a row the error was reported: an error that repeats
   * the latest one counts here rather than as a new entry.
   */
  readonly count: number;
  /** When it was last reported, in milliseconds since the epoch. */
  readonly timestamp: number;
}

/**
 * Declares the interface for the native Skia API
 */
export interface Skia {
  Point: (x: number, y: number) => SkPoint;
  XYWHRect: (x: number, y: number, width: number, height: number) => SkHostRect;
  RuntimeShaderBuilder: (rt: SkRuntimeEffect) => SkRuntimeShaderBuilder;
  RRectXY: (rect: SkRect, rx: number, ry: number) => SkRRect;
  RSXform: (scos: number, ssin: number, tx: number, ty: number) => SkRSXform;
  RSXformFromRadians: (
    scale: number,
    radians: number,
    tx: number,
    ty: number,
    px: number,
    py: number
  ) => SkRSXform;
  Color: (color: Color) => SkColor;
  ContourMeasureIter: (
    path: SkPath,
    forceClosed: boolean,
    resScale: number
  ) => SkContourMeasureIter;
  Paint: () => SkPaint;
  PictureRecorder: () => SkPictureRecorder;
  Picture: PictureFactory;
  Path: PathFactory;
  PathBuilder: PathBuilderFactory;
  Matrix: (matrix?: readonly number[]) => SkMatrix;
  ColorFilter: ColorFilterFactory;
  Font: (typeface?: SkTypeface, size?: number) => SkFont;
  Typeface: TypefaceFactory;
  TypefaceFontProvider: TypefaceFontProviderFactory;
  FontMgr: FontMgrFactory;
  MaskFilter: MaskFilterFactory;
  RuntimeEffect: RuntimeEffectFactory;
  ImageFilter: ImageFilterFactory;
  Shader: ShaderFactory;
  PathEffect: PathEffectFactory;
  /**
   * Returns an Vertices based on the given positions and optional parameters.
   * See SkVertices.h (especially the Builder) for more details.
   * @param mode
   * @param positions - a list of points, or a Float32Array of interleaved
   * x, y pairs. The Float32Array is copied in one go, which is much faster
   * for large meshes that are rebuilt on every frame.
   * @param textureCoordinates - in the same form as positions.
   * @param colors - either a list of int colors or a flattened color array.
   * @param indices
   * @param isVolatile
   */
  MakeVertices(
    mode: VertexMode,
    positions: SkPoint[] | Float32Array,
    textureCoordinates?: SkPoint[] | Float32Array | null,
    colors?: SkColor[],
    indices?: number[] | null,
    isVolatile?: boolean
  ): SkVertices;
  Data: DataFactory;
  Image: ImageFactory;
  AnimatedImage: AnimatedImageFactory;
  SVG: SVGFactory;
  TextBlob: TextBlobFactory;
  /**
   * Creates an empty shape blob: a mutable batch of filled rectangles, rounded
   * rectangles and circles drawn with `canvas.drawShapes(blob)` in one draw
   * call. See {@link SkShapeBlob}.
   */
  ShapeBlob(options?: ShapeBlobOptions): SkShapeBlob;
  Surface: SurfaceFactory;
  ParagraphBuilder: ParagraphBuilderFactory;
  Skottie: SkottieFactory;
  ValueStore(): JSIValueStore;
  /**
   * `store` is the value store of the canvas the recording is for, and `ids`
   * tells its shared values apart: the same one for every recording of it.
   */
  Recorder(store?: JSIValueStore, ids?: WeakMap<object, number>): JSIRecorder;
  /**
   * Returns the GPU memory nothing uses to the system. Most apps should never
   * call it: Skia reuses the memory of what you dispose of, and purges on its
   * own when the system is short of memory and, on Android, each time the app
   * goes to the background.
   *
   * It is meant for a one-off peak (a video export) followed by a long
   * stretch that needs far less GPU memory. Not for a render loop, not after
   * each `dispose()`, not on unmount: memory Skia would have reused has to be
   * requested from the system again. What is alive is not affected.
   *
   * Returns right away; the memory is freed in the background, or once the
   * app is active again on iOS. A no-op on the Web.
   */
  purgeGPUResources(): void;
  /**
   * Sets the GPU memory budgets (see `SkGPUBudgets`). The defaults suit most
   * apps. This is for an app that manages its own memory: it lowers Skia's
   * caches as it nears its memory limit and raises them when there is room
   * again. A lowered budget frees what is over it.
   *
   * Each recorder takes a new recorder budget on its own thread: the calling
   * thread at once, the render threads shortly after, and a worklet runtime
   * the next time it draws. Throws a TypeError for a budget that is not a
   * number, and a RangeError for a negative one. A no-op on the Web.
   */
  setGPUBudgets(budgets: SkGPUBudgets): void;
  /**
   * What the GPU memory caches hold, and their budgets (see
   * `setGPUBudgets`), to tell Skia's share of the app's memory apart from
   * the rest. The recorders of other threads are counted as of the last
   * time each one drew or was trimmed. Zeros on the Web.
   */
  getGPUMemory(): SkGPUMemory;
  /**
   * The latest errors of the GPU device, oldest first: the 32 latest entries
   * (see `SkGPUError`), a new array on each read. They are the errors
   * nothing else tells JS of: the device reports them to React Native Skia
   * alone, so that a `GPUDevice` imported from `getNativeDevice()` gets no
   * `uncapturederror` for them, and they were only written to the native
   * log. Read it to report what went wrong on a user's device: when a canvas
   * stays blank, after `Skia.gpu.lost`, or now and then.
   *
   * It covers every device Skia creates, the ones that replace a lost device
   * included, and the calls React Native WebGPU makes on the imported
   * device. Release builds skip some validation checks on the first device.
   * Shader compilation errors can still appear as validation errors.
   * Reading never starts the GPU. An empty array on the Web.
   */
  getGPUErrors(): SkGPUError[];
  /**
   * The selected adapter's capabilities and the features and limits enabled
   * on Skia's device. Probes the GPU on first use, like `Skia.gpu`. Returns
   * a fresh snapshot on each call, or null on the web, while the GPU is
   * unavailable, or if Dawn cannot read the capabilities. Read again after
   * `Skia.gpu.lost` resolves to inspect the replacement.
   */
  getGPUCapabilities(): SkGPUCapabilities | null;
  /**
   * Raw WGPUDevice pointer of Skia's Graphite device, as a BigInt. Pass it to
   * react-native-webgpu's importDevice() to get a GPUDevice sharing Skia's
   * device (zero-copy interop). Native only.
   */
  getNativeDevice(): bigint;
  /**
   * The GPU Skia renders with, or why there is none. See {@link SkGPUInfo}.
   */
  readonly gpu: SkGPUInfo;
}

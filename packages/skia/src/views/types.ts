import type { ViewProps } from "react-native";
import type { SharedValue } from "react-native-reanimated";

import type { SkGraphiteContext, SkImage, SkRect, SkSize } from "../skia/types";

/** The Android view a canvas draws into, see {@link AndroidCanvasProps}. */
export type AndroidBackingView = "TextureView" | "SurfaceView";

/** The options of a canvas backed by a `TextureView`, the default. */
export interface AndroidTextureViewProps {
  /**
   * A `TextureView`: a regular view, composited like any other (parent
   * transforms, clipping, alpha and z-order apply), at the price of an extra
   * texture copy and typically a frame of latency. The default.
   */
  backingView?: "TextureView";
  /**
   * Declares that the canvas covers every pixel of its bounds, so the UI
   * toolkit skips blending the view. Defaults to false. Applied in place.
   */
  opaque?: boolean;
}

/** The options of a canvas backed by a `SurfaceView`. */
export interface AndroidSurfaceViewProps {
  /**
   * A `SurfaceView`: each frame goes to the system compositor as its own
   * layer, the fastest path, with no extra copy. It is not view content:
   * parent transforms, clipping, rounded corners and z-order with sibling
   * views do not apply to it.
   */
  backingView: "SurfaceView";
  /**
   * Declares that the canvas covers every pixel of its bounds, so the
   * compositor skips blending the layer and can show it through a hardware
   * overlay. Defaults to true: a translucent `SurfaceView` blends against
   * what is below the window, usually black, rather than the React Native
   * views beneath it (pair it with `zOrderOnTop`). Applied in place; a
   * `highBitDepth` canvas is always opaque.
   */
  opaque?: boolean;
  /**
   * Composite above every React Native view in the window, ignoring
   * `zIndex`. Defaults to false. Applied in place on Android 11 and later;
   * read once, at mount, before that.
   */
  zOrderOnTop?: boolean;
  /**
   * Composite above the other `SurfaceView`s below the window (video players,
   * other canvases), while staying below the window itself. Defaults to
   * false; `zOrderOnTop` takes precedence. Applied in place on Android 11 and
   * later; read once, at mount, before that.
   */
  zOrderMediaOverlay?: boolean;
}

/**
 * Android-only rendering options: the native view behind the canvas and its
 * options. The view is created when the canvas mounts and kept: a change of
 * `backingView` is ignored, with a warning in development; remount the canvas
 * (with a `key`) to change it. `opaque` applies in place, and so do the
 * z-order options on Android 11 and later. Ignored on iOS and web.
 */
export type AndroidCanvasProps =
  AndroidTextureViewProps | AndroidSurfaceViewProps;

/** A snapshot of one canvas. Times are in milliseconds. */
export interface CanvasStats {
  /** Monotonic time of this read. Subtract two timestamps to get an interval. */
  readonly timestamp: number;
  /** Cumulative since the view mounted. Reading the stats never resets them. */
  readonly frames: {
    /** From binding the view to its first present, or null until then. */
    readonly timeToFirstFrame: number | null;
    /** Frames handed to the window (on web, painted to the canvas element). */
    readonly presented: number;
    /** Recordings produced for the view, including any still waiting. */
    readonly recordingsCompleted: number;
    /** Frames ready too late for an open display slot. Always zero on web. */
    readonly missedDeadlines: number;
    /** Submissions whose presentation was postponed. Always zero on web. */
    readonly deferredPresents: number;
    /** Elapsed time recording completed frames. */
    readonly totalRecordingTime: number;
    /** Elapsed time submitting frames, including those presented later. */
    readonly totalSubmissionTime: number;
  };
  /** Current drawing target, or null while the view has no sized surface. */
  readonly surface: {
    readonly pixelWidth: number;
    readonly pixelHeight: number;
    /** The format granted to the canvas, which can differ from the request. */
    readonly format: GPUTextureFormat;
    /** One tightly packed color buffer, excluding padding and other buffers. */
    readonly bytesPerBuffer: number;
  } | null;
}

export interface ISkiaViewApi {
  web?: boolean;
  /**
   * The id a view about to mount registers under. Ids are unique for the
   * life of the process, not of the JS runtime: the native registries
   * outlive a reload, and the views of the bundle being replaced leave them
   * while the new bundle is already mounting.
   */
  allocateNativeID: () => number;
  setJSIProperty: <T>(
    nativeId: number,
    name: string,
    value: T,
    /** Web only, when handing the view a picture. */
    recordingTime?: number
  ) => void;
  requestRedraw: (nativeId: number) => void;
  /**
   * Reads the shared values into the value store of the recording held for
   * the view and schedules a redraw. Native only; called from a worklet on
   * every frame. Until the view registers, the recording is queued for it and
   * kept current all the same. `readerId` and the order of the values are
   * those of the `SharedValueReader` of the canvas; ignored for another value store.
   */
  applyUpdates: (
    nativeId: number,
    readerId: number,
    values: SharedValue<unknown>[]
  ) => void;
  /**
   * Renders the view into an offscreen surface and returns a GPU image of
   * it, on the calling thread. Native: the declarative content is replayed
   * with its latest values; otherwise the current frame is.
   */
  makeImageSnapshot: (nativeId: number, rect?: SkRect) => SkImage;
  getStats: (nativeId: number) => CanvasStats;
  size: (nativeId: number) => SkSize;
  /**
   * The recording side of a view: its native id, the layout size in points,
   * the props its surface format follows from, and whether its recordings
   * use device independent fonts (set again with `setJSIProperty` when the
   * prop changes).
   */
  makeGraphiteContext: (
    nativeId: number,
    width: number,
    height: number,
    opaque: boolean,
    highBitDepth: boolean,
    deviceIndependentFonts?: boolean
  ) => SkGraphiteContext;
  /**
   * Retires what `makeGraphiteContext` made for a view id, once the view
   * component unmounts. A no-op when a view bound to the id: its own
   * teardown retires it. A context still held keeps its target for the
   * native view to bind to, as React's StrictMode runs the unmount cleanup
   * right after mount and keeps the first effect run's context. On the web
   * the view owns its context; a no-op.
   */
  destroyGraphiteContext: (nativeId: number) => void;
}

/**
 * The color space a canvas renders in, see {@link SkiaBaseViewProps.colorSpace}.
 */
export type CanvasColorSpace = "srgb" | "display-p3";

/** The props every Skia view takes, whichever way it is drawn. */
export interface SkiaBaseViewProps extends ViewProps {
  /**
   * Renders into a surface with more than 8 bits per channel (16-bit float on
   * iOS, 10-bit on Android) to avoid banding in subtle gradients. On Android
   * it needs a `SurfaceView` (see `android.backingView`), which it makes
   * opaque, as the 10-bit format only has 2 bits of alpha. Read once, when
   * the canvas mounts: a change is ignored, with a warning in development;
   * remount the canvas (with a `key`) to change it.
   */
  highBitDepth?: boolean;

  /**
   * The color space the canvas renders in. By default, Display P3 on Apple
   * devices with a wide color gamut display, sRGB everywhere else. Use
   * `"srgb"` to match offscreen rendering (`drawAsImage`,
   * `Skia.Surface.MakeOffscreen`, snapshots). Android and the web always
   * render in sRGB. Read once, when the canvas mounts, like `highBitDepth`.
   */
  colorSpace?: CanvasColorSpace;

  /**
   * Draws text with device independent (distance field) fonts: a glyph is
   * rasterized once and reused under any rotation or scale, instead of
   * being rasterized again for every new transform. Turn it on for text that
   * rotates or scales on every frame, where it is many times faster (6,000
   * rotating text blobs: 4 to 30 fps on an iPhone 14 Pro). It costs more
   * GPU time per glyph and draws slightly softer glyphs, which text that only
   * moves pays for nothing, so it is off by default. Glyphs smaller than
   * about 18 pixels are drawn as usual. Can be changed at any time. Native
   * only, ignored on web.
   */
  deviceIndependentFonts?: boolean;

  /**
   * Android-only rendering options: the native view behind the canvas and its
   * options, see {@link AndroidCanvasProps}. Ignored on iOS and web.
   */
  android?: AndroidCanvasProps;

  /** @deprecated Does nothing: on web, every view shares one WebGL context. */
  __destroyWebGLContextAfterRender?: boolean;
}

export type SkiaGraphiteViewNativeProps = SkiaBaseViewProps;

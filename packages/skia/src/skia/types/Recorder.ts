import type { SharedValue } from "react-native-reanimated";

import type {
  ArcProps,
  TextProps,
  AtlasProps,
  BlurMaskFilterProps,
  BoxProps,
  BoxShadowProps,
  CircleProps,
  CTMProps,
  DiffRectProps,
  GlyphsProps,
  ImageProps,
  ImageSVGProps,
  LineProps,
  NodeType,
  OvalProps,
  PaintProps,
  ParagraphProps,
  PatchProps,
  PathProps,
  PictureProps,
  PointsProps,
  RectProps,
  RoundedRectProps,
  TextBlobProps,
  TextPathProps,
  VerticesProps,
  SkottieProps,
  DrawingNodeProps,
} from "../../dom/types";
import type { AnimatedProps } from "../../renderer/processors/Animations/Animations";

import type { SkPicture } from "./Picture";

export interface BaseRecorder {
  /** Starts the display list of a node, nested in the one being recorded. */
  beginList(props?: AnimatedProps<Pick<DrawingNodeProps, "zIndex">>): void;
  /**
   * Ends the display list of a node. Returns its handle for `insert()`, when
   * the recorder keeps the nodes for the next recording.
   */
  endList(): number | void;
  savePaint(props: AnimatedProps<PaintProps>, standalone: boolean): void;
  restorePaint(): void;
  restorePaintDeclaration(): void;
  materializePaint(): void;
  pushPathEffect(pathEffectType: NodeType, props: AnimatedProps<unknown>): void;
  pushImageFilter(
    imageFilterType: NodeType,
    props: AnimatedProps<unknown>
  ): void;
  pushColorFilter(
    colorFilterType: NodeType,
    props: AnimatedProps<unknown>
  ): void;
  pushShader(
    shaderType: NodeType,
    props: AnimatedProps<unknown>,
    children: number
  ): void;
  pushBlurMaskFilter(props: AnimatedProps<BlurMaskFilterProps>): void;
  composePathEffect(): void;
  composeColorFilter(): void;
  composeImageFilter(): void;
  saveCTM(props: AnimatedProps<CTMProps>): void;
  restoreCTM(): void;
  drawPaint(): void;
  saveLayer(): void;
  saveBackdropFilter(): void;
  drawBox(
    boxProps: AnimatedProps<BoxProps>,
    shadows: AnimatedProps<BoxShadowProps>[]
  ): void;
  drawImage(props: AnimatedProps<ImageProps>): void;
  drawCircle(props: AnimatedProps<CircleProps>): void;
  drawPoints(props: AnimatedProps<PointsProps>): void;
  drawPath(props: AnimatedProps<PathProps>): void;
  drawRect(props: AnimatedProps<RectProps>): void;
  drawRRect(props: AnimatedProps<RoundedRectProps>): void;
  drawOval(props: AnimatedProps<OvalProps>): void;
  drawArc(props: AnimatedProps<ArcProps>): void;
  drawLine(props: AnimatedProps<LineProps>): void;
  drawPatch(props: AnimatedProps<PatchProps>): void;
  drawVertices(props: AnimatedProps<VerticesProps>): void;
  drawDiffRect(props: AnimatedProps<DiffRectProps>): void;
  drawText(props: AnimatedProps<TextProps>): void;
  drawTextPath(props: AnimatedProps<TextPathProps>): void;
  drawTextBlob(props: AnimatedProps<TextBlobProps>): void;
  drawGlyphs(props: AnimatedProps<GlyphsProps>): void;
  drawPicture(props: AnimatedProps<PictureProps>): void;
  drawImageSVG(props: AnimatedProps<ImageSVGProps>): void;
  drawParagraph(props: AnimatedProps<ParagraphProps>): void;
  drawSkottie(props: AnimatedProps<SkottieProps>): void;
  drawAtlas(props: AnimatedProps<AtlasProps>): void;
}

/** What reads the shared values of the display list a canvas shows. */
export interface SharedValueReader {
  /**
   * To pass to `SkiaViewApi.applyUpdates` with the shared values. It reads
   * them for the display lists presented later too, for as long as `present()`
   * returns no other reader.
   */
  readonly id: number;
  /** In the order `SkiaViewApi.applyUpdates` expects them. */
  readonly sharedValues: SharedValue<unknown>[];
}

/**
 * What a recorder produces: a tree of display lists, one per node, which
 * nothing can change. Native only.
 */
export interface JSIDisplayList {
  /**
   * Plays the display list into a picture, on the calling thread, with the
   * current values of its shared values, read here. On Reanimated 4 each read
   * is a blocking round trip to the UI thread: this is for a display list that
   * is not presented. Presenting it takes its shared values: this then throws
   * until `SkiaViewApi.applyUpdates` has read them.
   */
  makePicture(): SkPicture;
  /**
   * Releases the wrapper's reference to the display list. One that a view
   * shows stays alive until the view replaces it or is torn down.
   */
  dispose(): void;
}

/**
 * What the recordings of a canvas share (the current values of its shared
 * values, and its nodes), and what puts them on screen. Native only.
 */
export interface JSICanvasStore {
  /** Of the display list on screen; null when it reads no shared value. */
  readonly reader: SharedValueReader | null;
  /**
   * Shows a display list, made by a recorder of this store, on a view, which
   * owns it from here on. The next recorder can insert its nodes. The view
   * draws it at once if the store has the value of every shared value it
   * reads, and otherwise once `SkiaViewApi.applyUpdates` has read them.
   *
   * Returns a reader when the mapper must restart: start one for its shared
   * values, or only stop the current one if there are none. Returns null when
   * there is nothing to do. When it throws, nothing changed.
   */
  present(nativeId: number, list: JSIDisplayList): SharedValueReader | null;
  /** Lets go of the nodes, the values and the shared values. */
  dispose(): void;
}

export interface JSIRecorder extends BaseRecorder {
  /**
   * Inserts nodes of the last display list as they were recorded: the first
   * `count` handles, doubles, of the buffer. When some of them have to be
   * recorded again, it inserts none, sets their handles to 0 and returns false.
   */
  insert(handles: ArrayBuffer, count: number): boolean;
  /**
   * Returns what was recorded. Recording read no shared value. Nothing can be
   * recorded after.
   */
  finish(): JSIDisplayList;
  /** Releases what an unfinished recorder holds. */
  dispose(): void;
}

import type { SharedValue } from "react-native-reanimated";

import type {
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
  saveGroup(props?: AnimatedProps<Pick<DrawingNodeProps, "zIndex">>): void;
  /**
   * Closes the group of a node. Returns its handle for `retain()`, when the
   * recorder keeps the nodes for the next recording.
   */
  restoreGroup(): number | void;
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

/**
 * What the recordings of a canvas share: the current values of its shared
 * values, and its nodes. Native only.
 */
export interface JSICanvasStore {
  dispose(): void;
}

export interface JSIRecorder extends BaseRecorder {
  /**
   * Adds nodes of earlier recordings as they were recorded: the first `count`
   * handles, doubles, of the buffer. When some of them have to be recorded
   * again, it adds none, sets their handles to 0 and returns false.
   */
  retain(handles: ArrayBuffer, count: number): boolean;
  /**
   * To call once the view has the recording: the next one can retain its
   * nodes. Nothing can be recorded after.
   */
  finish(): void;
  /**
   * Whether a reader (see `openReader()`) reads the shared values of the
   * recording, and no other.
   */
  isReading(readerId: number): boolean;
  /**
   * Plays the recording into a picture, on the calling thread, with the
   * current values of the shared values it still holds, read here. On
   * Reanimated 4 each read is a blocking round trip to the UI thread: this
   * is for a recording that no view and no mapper will update. Throws once
   * `getSharedValues()` has taken the shared values and nothing has passed
   * their values back through `SkiaViewApi.applyUpdates` yet.
   */
  makePicture(): SkPicture;
  /**
   * The shared values the recording reads, in the order
   * `SkiaViewApi.applyUpdates` expects them. The recording hands them out
   * once and lets go of them: recording a shared value after this throws.
   * Recording read none of them (see `useCurrentValues()`). `known` are those
   * of the last recording, for the nodes retained from it.
   */
  getSharedValues(known?: SharedValue<unknown>[]): SharedValue<unknown>[];
  /**
   * To call once everything is recorded. Whether the value store holds the
   * value of every shared value of the recording, read for an earlier one,
   * so that the view draws it at once. Otherwise the view does once
   * `SkiaViewApi.applyUpdates` has read every one of them.
   */
  useCurrentValues(): boolean;
  /**
   * Registers the shared values of the recording, in the order of
   * `getSharedValues()`, and returns the id to pass to
   * `SkiaViewApi.applyUpdates` with them. It reads them for every recording
   * of the value store, those that follow included.
   */
  openReader(): number;
  /**
   * Releases the wrapper's reference to the native recorder. A recording
   * that a view owns stays alive until the view replaces it or is torn down.
   */
  dispose(): void;
}

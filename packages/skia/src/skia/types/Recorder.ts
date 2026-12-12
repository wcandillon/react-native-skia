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
  restoreGroup(): void;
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

export interface JsiRecorder extends BaseRecorder {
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
   * Nothing has read them: the recording draws its animated properties only
   * once `SkiaViewApi.applyUpdates` has passed their values back.
   */
  getSharedValues(): SharedValue<unknown>[];
  /**
   * Unique id of the native recording, used to tag the updates sent to the
   * view that owns it.
   */
  getId(): number;
  /**
   * Names the recording this one replaces in its view (its `getId()`), and
   * for each shared value of this one, in the order of `getSharedValues()`,
   * its index among the shared values of that recording, or -1 when that
   * recording does not read it. The view then draws this recording with the
   * values that one read last, until the mapper of this one has run, when
   * every shared value has an index and is read for the same types.
   */
  setPredecessor(recorderId: number, slots: number[]): void;
  /**
   * Releases the wrapper's reference to the native recorder. A recording
   * that a view owns stays alive until the view replaces it or is torn down.
   */
  dispose(): void;
}

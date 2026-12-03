import { readText } from "skia-wasm";

import type {
  SkSkottieAnimation,
  SlotInfo,
  SlottableTextProperty,
} from "../types/Skottie";
import type { SkCanvas, SkColor, SkPoint, SkRect } from "../types";
import { Color } from "../web/JsiSkColor";

import type { WebContext } from "./Host";
import { HostObject } from "./Host";
import type { JsiSkCanvas } from "./JsiSkCanvas";
import { JsiSkRect } from "./JsiSkRect";
import { JsiSkTypeface } from "./JsiSkTypeface";

// The key lists of sk_skottie_keys(), as rn_skottie.cpp numbers them.
enum Keys {
  ColorProps,
  OpacityProps,
  TransformProps,
  TextProps,
  ColorSlots,
  ScalarSlots,
  Vec2Slots,
  ImageSlots,
  TextSlots,
}

// The floats of a text slot (see rn_skottie.cpp).
const TextFloats = 26;

/**
 * A Skottie animation: its pointer is a skwasm::SkottieObject (see
 * rn_skottie.cpp in skia-wasm).
 */
export class JsiSkottieAnimation
  extends HostObject<"SkottieAnimation">
  implements SkSkottieAnimation
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "SkottieAnimation", (p) =>
      ctx.module._sk_skottie_delete(p)
    );
  }

  private get m() {
    return this.ctx.module;
  }

  private get a() {
    return HostObject.fromValue(this);
  }

  private floats(at: number, count: number) {
    return this.m.HEAPF32.slice(at >> 2, (at >> 2) + count);
  }

  private keys(kind: Keys) {
    const count = this.m._sk_skottie_keys(this.a, kind);
    const keys: string[] = [];
    for (let i = 0; i < count; i++) {
      keys.push(readText(this.m, this.m._sk_skottie_key(i)));
    }
    return keys;
  }

  // ---- Playback.

  duration() {
    return this.m._sk_skottie_duration(this.a);
  }

  fps() {
    return this.m._sk_skottie_fps(this.a);
  }

  size() {
    const [width, height] = this.floats(this.m._sk_skottie_size(this.a), 2);
    return { width, height };
  }

  version() {
    return readText(this.m, this.m._sk_skottie_version(this.a));
  }

  seekFrame(frame: number, damageRect?: SkRect) {
    const at = this.m._sk_skottie_seek_frame(this.a, frame);
    if (damageRect instanceof JsiSkRect) {
      const [x, y, width, height] = this.floats(at, 4);
      damageRect.setXYWH(x, y, width, height);
    }
  }

  render(canvas: SkCanvas, dstRect?: SkRect) {
    const { scratch } = this.ctx;
    scratch.reset();
    const rect = dstRect ? scratch.floats(JsiSkRect.fromValue(dstRect)) : 0;
    // The wrapper of a canvas of the web API: its pointer is the SkCanvas*.
    const c = HostObject.fromValue(canvas as JsiSkCanvas);
    this.m._sk_skottie_render(this.a, c, rect);
  }

  // ---- Properties, by node name.

  getColorProps() {
    const { scratch } = this.ctx;
    return this.keys(Keys.ColorProps).map((key) => {
      scratch.reset();
      const at = this.m._sk_skottie_get_color(this.a, scratch.text(key));
      return { key, value: this.floats(at, 4) };
    });
  }

  getOpacityProps() {
    const { scratch } = this.ctx;
    return this.keys(Keys.OpacityProps).map((key) => {
      scratch.reset();
      return {
        key,
        value: this.m._sk_skottie_get_opacity(this.a, scratch.text(key)),
      };
    });
  }

  getTextProps() {
    const { scratch } = this.ctx;
    return this.keys(Keys.TextProps).map((key) => {
      scratch.reset();
      const id = scratch.text(key);
      const text = readText(this.m, this.m._sk_skottie_get_text(this.a, id));
      const size = this.m._sk_skottie_get_text_size(this.a, id);
      return { key, value: { text, size } };
    });
  }

  getTransformProps() {
    const { scratch } = this.ctx;
    return this.keys(Keys.TransformProps).map((key) => {
      scratch.reset();
      const at = this.m._sk_skottie_get_transform(this.a, scratch.text(key));
      const v = this.floats(at, 9);
      return {
        key,
        value: {
          anchor: { x: v[0], y: v[1] },
          position: { x: v[2], y: v[3] },
          scale: { x: v[4], y: v[5] },
          rotation: v[6],
          skew: v[7],
          skewAxis: v[8],
        },
      };
    });
  }

  setColor(key: string, color: SkColor) {
    const { scratch } = this.ctx;
    scratch.reset();
    return (
      this.m._sk_skottie_set_color(
        this.a,
        scratch.text(key),
        scratch.floats(Color(color))
      ) !== 0
    );
  }

  setText(key: string, text: string, size: number) {
    const { scratch } = this.ctx;
    scratch.reset();
    return (
      this.m._sk_skottie_set_text(
        this.a,
        scratch.text(key),
        scratch.text(text),
        size
      ) !== 0
    );
  }

  setOpacity(key: string, opacity: number) {
    const { scratch } = this.ctx;
    scratch.reset();
    return (
      this.m._sk_skottie_set_opacity(this.a, scratch.text(key), opacity) !== 0
    );
  }

  setTransform(
    key: string,
    anchor: SkPoint,
    position: SkPoint,
    scale: SkPoint,
    rotation: number,
    skew: number,
    skewAxis: number
  ) {
    const { scratch } = this.ctx;
    scratch.reset();
    const values = scratch.floats([
      anchor.x,
      anchor.y,
      position.x,
      position.y,
      scale.x,
      scale.y,
      rotation,
      skew,
      skewAxis,
    ]);
    return (
      this.m._sk_skottie_set_transform(this.a, scratch.text(key), values) !== 0
    );
  }

  // ---- Slots.

  getSlotInfo(): SlotInfo {
    return {
      colorSlotIDs: this.keys(Keys.ColorSlots),
      scalarSlotIDs: this.keys(Keys.ScalarSlots),
      vec2SlotIDs: this.keys(Keys.Vec2Slots),
      imageSlotIDs: this.keys(Keys.ImageSlots),
      textSlotIDs: this.keys(Keys.TextSlots),
    };
  }

  setColorSlot(key: string, color: SkColor) {
    const { scratch } = this.ctx;
    scratch.reset();
    return (
      this.m._sk_skottie_set_color_slot(
        this.a,
        scratch.text(key),
        scratch.floats(Color(color))
      ) !== 0
    );
  }

  setScalarSlot(key: string, scalar: number) {
    const { scratch } = this.ctx;
    scratch.reset();
    return (
      this.m._sk_skottie_set_scalar_slot(this.a, scratch.text(key), scalar) !==
      0
    );
  }

  setVec2Slot(key: string, vec2: SkPoint) {
    const { scratch } = this.ctx;
    scratch.reset();
    return (
      this.m._sk_skottie_set_vec2_slot(
        this.a,
        scratch.text(key),
        vec2.x,
        vec2.y
      ) !== 0
    );
  }

  /** Updates the fields that `text` gives, keeping the others. */
  setTextSlot(key: string, text: SlottableTextProperty): boolean {
    const { scratch } = this.ctx;
    scratch.reset();
    const values = new Array<number>(TextFloats).fill(NaN);
    const numbers = [
      text.textSize,
      text.minTextSize,
      text.maxTextSize,
      text.strokeWidth,
      text.lineHeight,
      text.lineShift,
      text.ascent,
      text.maxLines,
      text.horizAlign,
      text.vertAlign,
      text.strokeJoin,
      text.direction,
      text.linebreak,
      text.resize,
    ];
    numbers.forEach((value, i) => {
      if (value !== undefined) {
        values[i] = value;
      }
    });
    if (text.boundingBox) {
      const { x, y, width, height } = text.boundingBox;
      values.splice(14, 4, x, y, width, height);
    }
    if (text.fillColor) {
      values.splice(18, 4, ...Color(text.fillColor));
    }
    if (text.strokeColor) {
      values.splice(22, 4, ...Color(text.strokeColor));
    }
    return (
      this.m._sk_skottie_set_text_slot(
        this.a,
        scratch.text(key),
        text.typeface ? HostObject.fromValue(text.typeface) : 0,
        text.text !== undefined ? scratch.text(text.text) : 0,
        scratch.floats(values)
      ) !== 0
    );
  }

  setImageSlot(key: string, assetName: string) {
    const { scratch } = this.ctx;
    scratch.reset();
    return (
      this.m._sk_skottie_set_image_slot(
        this.a,
        scratch.text(key),
        scratch.text(assetName)
      ) !== 0
    );
  }

  getColorSlot(key: string): SkColor | null {
    const { scratch } = this.ctx;
    scratch.reset();
    const id = scratch.text(key);
    const at = this.m._sk_skottie_get_color_slot(this.a, id);
    return at === 0 ? null : this.floats(at, 4);
  }

  getScalarSlot(key: string) {
    const { scratch } = this.ctx;
    scratch.reset();
    const id = scratch.text(key);
    const at = this.m._sk_skottie_get_scalar_slot(this.a, id);
    return at === 0 ? null : this.m.HEAPF32[at >> 2];
  }

  getVec2Slot(key: string): SkPoint | null {
    const { scratch } = this.ctx;
    scratch.reset();
    const id = scratch.text(key);
    const at = this.m._sk_skottie_get_vec2_slot(this.a, id);
    if (at === 0) {
      return null;
    }
    const [x, y] = this.floats(at, 2);
    return { x, y };
  }

  getTextSlot(key: string): SlottableTextProperty | null {
    const { scratch } = this.ctx;
    scratch.reset();
    const id = scratch.text(key);
    const at = this.m._sk_skottie_get_text_slot(this.a, id);
    if (at === 0) {
      return null;
    }
    const v = this.floats(at, TextFloats);
    const text = this.m._sk_skottie_get_text_slot_text(this.a, id);
    const slot: SlottableTextProperty = {
      text: readText(this.m, text),
      textSize: v[0],
      minTextSize: v[1],
      maxTextSize: v[2],
      strokeWidth: v[3],
      lineHeight: v[4],
      lineShift: v[5],
      ascent: v[6],
      maxLines: v[7],
      horizAlign: v[8],
      vertAlign: v[9],
      strokeJoin: v[10],
      direction: v[11],
      linebreak: v[12],
      resize: v[13],
      boundingBox: new JsiSkRect(this.ctx, v[14], v[15], v[16], v[17]),
      fillColor: v.slice(18, 22),
      strokeColor: v.slice(22, 26),
    };
    const typeface = this.m._sk_skottie_text_slot_typeface(this.a, id);
    if (typeface !== 0) {
      slot.typeface = new JsiSkTypeface(this.ctx, typeface);
    }
    return slot;
  }
}

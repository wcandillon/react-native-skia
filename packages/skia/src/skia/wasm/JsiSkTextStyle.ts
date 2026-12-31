import type { SkColor, SkTextFontStyle, SkTextStyle } from "../types";
import { FontSlant, FontWeight, FontWidth } from "../types";

import type { WebContext } from "./Host";

/**
 * A style as rn_paragraph.cpp reads it: tags, each followed by its values,
 * ending with 0, and the strings the tags take, in order.
 */
export class StyleEncoding {
  readonly values: number[] = [];
  readonly strings: string[] = [];

  color(color: SkColor) {
    this.values.push(color[0], color[1], color[2], color[3]);
  }

  fontStyle(style: SkTextFontStyle) {
    this.values.push(
      style.weight ?? FontWeight.Normal,
      style.width ?? FontWidth.Normal,
      style.slant ?? FontSlant.Upright
    );
  }

  /** The values and the strings in scratch, as a pair of pointers. */
  write(ctx: WebContext) {
    const { scratch } = ctx;
    const values = scratch.floats(this.values);
    // Each string ends with a NUL: scratch.text() adds the last one.
    const strings = scratch.text(this.strings.map((s) => s + "\0").join(""));
    return { values, strings };
  }
}

const has = <T>(value: T | null | undefined): value is T =>
  value !== undefined && value !== null;

export class JsiSkTextStyle {
  /** Appends the tags of a text style (see readTextStyle in C++), and 0. */
  static encode(style: SkTextStyle, out: StyleEncoding) {
    const { values, strings } = out;
    if (has(style.backgroundColor)) {
      values.push(1);
      out.color(style.backgroundColor);
    }
    if (has(style.color)) {
      values.push(2);
      out.color(style.color);
    }
    if (has(style.decoration)) {
      values.push(3, style.decoration);
    }
    if (has(style.decorationColor)) {
      values.push(4);
      out.color(style.decorationColor);
    }
    if (has(style.decorationThickness)) {
      values.push(5, style.decorationThickness);
    }
    if (has(style.decorationStyle)) {
      values.push(6, style.decorationStyle);
    }
    if (has(style.fontFamilies)) {
      values.push(7, style.fontFamilies.length);
      strings.push(...style.fontFamilies);
    }
    if (has(style.fontFeatures)) {
      values.push(8, style.fontFeatures.length);
      style.fontFeatures.forEach(({ name, value }) => {
        values.push(value);
        strings.push(name);
      });
    }
    if (has(style.fontVariations)) {
      values.push(9, style.fontVariations.length);
      style.fontVariations.forEach(({ axis, value }) => {
        values.push(value);
        strings.push(axis);
      });
    }
    if (has(style.fontSize)) {
      values.push(10, style.fontSize);
    }
    if (has(style.fontStyle)) {
      values.push(11);
      out.fontStyle(style.fontStyle);
    }
    if (has(style.foregroundColor)) {
      values.push(12);
      out.color(style.foregroundColor);
    }
    if (has(style.heightMultiplier)) {
      values.push(13, style.heightMultiplier);
    }
    if (has(style.halfLeading)) {
      values.push(14, style.halfLeading ? 1 : 0);
    }
    if (has(style.letterSpacing)) {
      values.push(15, style.letterSpacing);
    }
    if (has(style.wordSpacing)) {
      values.push(16, style.wordSpacing);
    }
    if (has(style.locale)) {
      values.push(17);
      strings.push(style.locale);
    }
    if (has(style.shadows)) {
      values.push(18, style.shadows.length);
      style.shadows.forEach((shadow) => {
        out.color(shadow.color ?? Float32Array.of(0, 0, 0, 1));
        values.push(
          shadow.offset?.x ?? 0,
          shadow.offset?.y ?? 0,
          shadow.blurRadius ?? 0
        );
      });
    }
    if (has(style.textBaseline)) {
      values.push(19, style.textBaseline);
    }
    values.push(0);
  }
}

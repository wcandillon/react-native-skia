import type { SkParagraphStyle, SkStrutStyle } from "../types";

import type { StyleEncoding } from "./JsiSkTextStyle";
import { JsiSkTextStyle } from "./JsiSkTextStyle";

const has = <T>(value: T | null | undefined): value is T =>
  value !== undefined && value !== null;

export class JsiSkParagraphStyle {
  /**
   * Appends the tags of a paragraph style (see paragraphStyleOf in C++), and
   * 0.
   */
  static encode(style: SkParagraphStyle, out: StyleEncoding) {
    const { values, strings } = out;
    if (has(style.disableHinting)) {
      values.push(1, style.disableHinting ? 1 : 0);
    }
    if (has(style.ellipsis)) {
      values.push(2);
      strings.push(style.ellipsis);
    }
    if (has(style.heightMultiplier)) {
      values.push(3, style.heightMultiplier);
    }
    if (has(style.maxLines)) {
      values.push(4, style.maxLines);
    }
    if (has(style.replaceTabCharacters)) {
      values.push(5, style.replaceTabCharacters ? 1 : 0);
    }
    if (has(style.textAlign)) {
      values.push(6, style.textAlign);
    }
    if (has(style.textDirection)) {
      values.push(7, style.textDirection);
    }
    if (has(style.textHeightBehavior)) {
      values.push(8, style.textHeightBehavior);
    }
    if (has(style.strutStyle)) {
      values.push(9);
      JsiSkParagraphStyle.encodeStrut(style.strutStyle, out);
    }
    if (has(style.textStyle)) {
      values.push(10);
      JsiSkTextStyle.encode(style.textStyle, out);
    }
    values.push(0);
  }

  private static encodeStrut(strut: SkStrutStyle, out: StyleEncoding) {
    const { values, strings } = out;
    if (has(strut.strutEnabled)) {
      values.push(1, strut.strutEnabled ? 1 : 0);
    }
    if (has(strut.fontFamilies)) {
      values.push(2, strut.fontFamilies.length);
      strings.push(...strut.fontFamilies);
    }
    if (has(strut.fontStyle)) {
      values.push(3);
      out.fontStyle(strut.fontStyle);
    }
    if (has(strut.fontSize)) {
      values.push(4, strut.fontSize);
    }
    if (has(strut.heightMultiplier)) {
      values.push(5, strut.heightMultiplier);
    }
    if (has(strut.halfLeading)) {
      values.push(6, strut.halfLeading ? 1 : 0);
    }
    if (has(strut.leading)) {
      values.push(7, strut.leading);
    }
    if (has(strut.forceStrutHeight)) {
      values.push(8, strut.forceStrutHeight ? 1 : 0);
    }
    values.push(0);
  }
}

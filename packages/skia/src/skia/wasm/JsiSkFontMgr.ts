import { readText } from "skia-wasm";

import type { FontStyle, SkFontMgr, SkTypeface } from "../types";
import { FontSlant, FontWeight, FontWidth } from "../types";

import type { WebContext } from "./Host";
import { RefHostObject } from "./Host";
import { JsiSkTypeface } from "./JsiSkTypeface";

/**
 * A font manager: an SkFontMgr with one reference. On the web it only knows
 * the typefaces registered with it (a TypefaceFontProvider).
 */
export class JsiSkFontMgr
  extends RefHostObject<"FontMgr">
  implements SkFontMgr
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "FontMgr");
  }

  countFamilies() {
    return this.ctx.module._sk_font_mgr_count_families(
      RefHostObject.fromValue(this)
    );
  }

  getFamilyName(index: number) {
    const { module } = this.ctx;
    return readText(
      module,
      module._sk_font_mgr_family_name(RefHostObject.fromValue(this), index)
    );
  }

  matchFamilyStyle(name: string, style: FontStyle): SkTypeface {
    if (!name || !style) {
      throw new Error("matchFamilyStyle requires a name and a style");
    }
    const { module, scratch } = this.ctx;
    scratch.reset();
    const typeface = module._sk_font_mgr_match_family_style(
      RefHostObject.fromValue(this),
      scratch.text(name),
      style.weight ?? FontWeight.Normal,
      style.width ?? FontWidth.Normal,
      style.slant ?? FontSlant.Upright
    );
    if (typeface === 0) {
      throw new Error(`Could not find font family ${name}`);
    }
    return new JsiSkTypeface(this.ctx, typeface);
  }
}

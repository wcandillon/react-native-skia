import type { SkTypefaceFontProvider } from "../types/Paragraph/TypefaceFontProvider";
import type { SkTypeface } from "../types";

import { RefHostObject } from "./Host";
import { JsiSkFontMgr } from "./JsiSkFontMgr";

export class JsiSkTypefaceFontProvider
  extends JsiSkFontMgr
  implements SkTypefaceFontProvider
{
  registerFont(typeface: SkTypeface, familyName: string) {
    const { module, scratch } = this.ctx;
    scratch.reset();
    module._sk_typeface_font_provider_register(
      RefHostObject.fromValue(this),
      RefHostObject.fromValue(typeface),
      scratch.text(familyName)
    );
  }
}

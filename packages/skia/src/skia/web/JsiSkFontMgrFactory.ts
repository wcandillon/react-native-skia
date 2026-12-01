import type { FontMgrFactory } from "../types";

import type { WebContext } from "./Host";
import { Host } from "./Host";
import { JsiSkFontMgr } from "./JsiSkFontMgr";

export class JsiSkFontMgrFactory extends Host implements FontMgrFactory {
  constructor(ctx: WebContext) {
    super(ctx);
  }

  // There are no system fonts on the web: a manager without families.
  System() {
    return new JsiSkFontMgr(
      this.ctx,
      this.ctx.module._sk_typeface_font_provider_new()
    );
  }
}

import type { TypefaceFontProviderFactory } from "../types";

import type { WebContext } from "./Host";
import { Host } from "./Host";
import { JsiSkTypefaceFontProvider } from "./JsiSkTypefaceFontProvider";

export class JsiSkTypefaceFontProviderFactory
  extends Host
  implements TypefaceFontProviderFactory
{
  constructor(ctx: WebContext) {
    super(ctx);
  }

  Make() {
    return new JsiSkTypefaceFontProvider(
      this.ctx,
      this.ctx.module._sk_typeface_font_provider_new()
    );
  }
}

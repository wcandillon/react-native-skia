import type {
  ParagraphBuilderFactory,
  SkParagraphStyle,
  SkTypefaceFontProvider,
} from "../types";

import type { WebContext } from "./Host";
import { Host, HostObject } from "./Host";
import { JsiSkParagraphBuilder } from "./JsiSkParagraphBuilder";
import { JsiSkParagraphStyle } from "./JsiSkParagraphStyle";
import { StyleEncoding } from "./JsiSkTextStyle";

export class JsiSkParagraphBuilderFactory
  extends Host
  implements ParagraphBuilderFactory
{
  constructor(ctx: WebContext) {
    super(ctx);
  }

  Make(
    paragraphStyle?: SkParagraphStyle,
    typefaceProvider?: SkTypefaceFontProvider
  ) {
    // There are no system fonts to fall back on.
    if (typefaceProvider === undefined) {
      throw new Error(
        "SkTypefaceFontProvider is required on React Native Web."
      );
    }
    const { module, scratch } = this.ctx;
    scratch.reset();
    const style = new StyleEncoding();
    JsiSkParagraphStyle.encode(paragraphStyle ?? {}, style);
    const { values, strings } = style.write(this.ctx);
    const builder = module._sk_rn_paragraph_builder_new(
      values,
      strings,
      HostObject.fromValue(typefaceProvider)
    );
    return new JsiSkParagraphBuilder(this.ctx, this.ctx.check(builder));
  }
}

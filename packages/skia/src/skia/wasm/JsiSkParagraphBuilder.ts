import type {
  SkParagraphBuilder,
  SkParagraph,
  SkTextStyle,
  SkPaint,
} from "../types";
import { PlaceholderAlignment, TextBaseline } from "../types";

import type { WebContext } from "./Host";
import { HostObject } from "./Host";
import { JsiSkParagraph } from "./JsiSkParagraph";
import { JsiSkTextStyle, StyleEncoding } from "./JsiSkTextStyle";

export class JsiSkParagraphBuilder
  extends HostObject<"ParagraphBuilder">
  implements SkParagraphBuilder
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "ParagraphBuilder", (p) =>
      ctx.module._sk_rn_paragraph_builder_delete(p)
    );
  }

  private get b() {
    return HostObject.fromValue(this);
  }

  addPlaceholder(
    width = 0,
    height = 0,
    alignment = PlaceholderAlignment.Baseline,
    baseline = TextBaseline.Alphabetic,
    offset = 0
  ): SkParagraphBuilder {
    this.ctx.module._sk_rn_paragraph_builder_add_placeholder(
      this.b,
      width,
      height,
      alignment,
      baseline,
      offset
    );
    return this;
  }

  addText(text: string): SkParagraphBuilder {
    const { module, scratch } = this.ctx;
    scratch.reset();
    const pointer = scratch.text(text);
    module._sk_rn_paragraph_builder_add_text(this.b, pointer, scratch.length);
    return this;
  }

  build(): SkParagraph {
    return new JsiSkParagraph(
      this.ctx,
      this.ctx.module._sk_rn_paragraph_builder_build(this.b)
    );
  }

  reset(): void {
    this.ctx.module._sk_rn_paragraph_builder_reset(this.b);
  }

  pushStyle(
    style: SkTextStyle,
    foregroundPaint?: SkPaint,
    backgroundPaint?: SkPaint
  ): SkParagraphBuilder {
    const { module, scratch } = this.ctx;
    scratch.reset();
    const encoding = new StyleEncoding();
    JsiSkTextStyle.encode(style, encoding);
    const { values, strings } = encoding.write(this.ctx);
    this.ctx.check(
      module._sk_rn_paragraph_builder_push(
        this.b,
        values,
        strings,
        HostObject.fromValueOrNull(foregroundPaint),
        HostObject.fromValueOrNull(backgroundPaint)
      )
    );
    return this;
  }

  pop(): SkParagraphBuilder {
    this.ctx.module._sk_rn_paragraph_builder_pop(this.b);
    return this;
  }
}

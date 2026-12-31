import type { SkFont } from "../types";
import type { TextBlobFactory } from "../types/TextBlob";
import type { SkRSXform } from "../types/RSXform";

import type { WebContext } from "./Host";
import { Host, HostObject } from "./Host";
import { JsiSkTextBlob } from "./JsiSkTextBlob";
import { JsiSkRSXform } from "./JsiSkRSXform";

export class JsiSkTextBlobFactory extends Host implements TextBlobFactory {
  constructor(ctx: WebContext) {
    super(ctx);
  }

  MakeFromText(str: string, font: SkFont) {
    const { module, scratch } = this.ctx;
    scratch.reset();
    const text = scratch.text(str);
    return new JsiSkTextBlob(
      this.ctx,
      module._sk_text_blob_from_text(
        text,
        scratch.length,
        HostObject.fromValue(font)
      )
    );
  }

  MakeFromGlyphs(glyphs: number[], font: SkFont) {
    const { module, scratch } = this.ctx;
    scratch.reset();
    return new JsiSkTextBlob(
      this.ctx,
      module._sk_text_blob_from_glyph_ids(
        scratch.uint16s(glyphs),
        glyphs.length,
        HostObject.fromValue(font)
      )
    );
  }

  MakeFromRSXform(str: string, rsxforms: SkRSXform[], font: SkFont) {
    const { module, scratch } = this.ctx;
    scratch.reset();
    const text = scratch.text(str);
    const { length } = scratch;
    return new JsiSkTextBlob(
      this.ctx,
      module._sk_text_blob_from_text_transforms(
        text,
        length,
        this.transforms(rsxforms),
        rsxforms.length,
        HostObject.fromValue(font)
      )
    );
  }

  MakeFromRSXformGlyphs(glyphs: number[], rsxforms: SkRSXform[], font: SkFont) {
    const { module, scratch } = this.ctx;
    scratch.reset();
    return new JsiSkTextBlob(
      this.ctx,
      module._sk_text_blob_from_transforms(
        scratch.uint16s(glyphs),
        this.transforms(rsxforms),
        Math.min(glyphs.length, rsxforms.length),
        HostObject.fromValue(font)
      )
    );
  }

  // scos, ssin, tx and ty of each transform, in scratch.
  private transforms(rsxforms: SkRSXform[]) {
    const values = new Float32Array(rsxforms.length * 4);
    rsxforms.forEach((xform, i) =>
      values.set(JsiSkRSXform.fromValue(xform), i * 4)
    );
    return this.ctx.scratch.floats(values);
  }
}

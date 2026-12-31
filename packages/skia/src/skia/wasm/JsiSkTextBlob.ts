import type { SkTextBlob } from "../types";

import type { WebContext } from "./Host";
import { HostObject } from "./Host";

export class JsiSkTextBlob
  extends HostObject<"TextBlob">
  implements SkTextBlob
{
  // Skia makes no blob without glyphs: the wrapper is empty, and draws
  // nothing.
  constructor(ctx: WebContext, pointer: number) {
    super(
      ctx,
      pointer,
      "TextBlob",
      (p) => ctx.module._sk_text_blob_unref(p),
      pointer === 0
    );
  }
}

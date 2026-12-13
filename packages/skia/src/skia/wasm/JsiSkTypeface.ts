import type { SkTypeface } from "../types";

import type { WebContext } from "./Host";
import { RefHostObject } from "./Host";

export class JsiSkTypeface
  extends RefHostObject<"Typeface">
  implements SkTypeface
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "Typeface");
  }

  get bold(): boolean {
    console.warn(
      "Typeface.bold is deprecated and will be removed in a future release. The property will return false."
    );
    return false;
  }

  get italic(): boolean {
    console.warn(
      "Typeface.italic is deprecated and will be removed in a future release. The property will return false."
    );
    return false;
  }

  getGlyphIDs(str: string, numCodePoints?: number): number[] {
    const { module, scratch } = this.ctx;
    scratch.reset();
    const typeface = RefHostObject.fromValue(this);
    const text = scratch.text(str);
    const { length } = scratch;
    // How many glyphs the text has, then the glyphs.
    const count = module._sk_typeface_glyphs(typeface, text, length, 0, 0);
    const glyphs = scratch.alloc(count * 2);
    module._sk_typeface_glyphs(typeface, text, length, glyphs, count);
    return glyphIDs(module.HEAPU8.buffer, glyphs, count, numCodePoints);
  }
}

/** The glyphs at `pointer`, cut or padded with 0 to `size` if given. */
export const glyphIDs = (
  buffer: ArrayBufferLike,
  pointer: number,
  count: number,
  size?: number
) => {
  const result = Array.from(new Uint16Array(buffer, pointer, count));
  if (size === undefined || size === count) {
    return result;
  }
  return size < count
    ? result.slice(0, size)
    : result.concat(new Array<number>(size - count).fill(0));
};

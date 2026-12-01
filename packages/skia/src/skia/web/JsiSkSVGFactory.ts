import type { SkData, SkFontMgr, SkSVG } from "../types";
import type { SVGFactory } from "../types/SVG/SVGFactory";
import { SkiaDecodeError } from "../types/Errors";

import type { WebContext } from "./Host";
import { Host, HostObject } from "./Host";
import { JsiSkData } from "./JsiSkData";
import { JsiSkSVG } from "./JsiSkSVG";

const encoder = new TextEncoder();

/**
 * Calls `fn` with a document (an SVG, a Lottie JSON) and its assets by name
 * as wasm sees them: the document, the names of the assets, the pointers to
 * their bytes and their lengths, and their count. The bytes are copied into
 * wasm for the call only. Uses the scratch memory: reset it before.
 */
export const withAssets = <T>(
  ctx: WebContext,
  document: Uint8Array,
  assets: Record<string, SkData | null> | undefined,
  fn: (
    document: number,
    names: number,
    bytes: number,
    lengths: number,
    count: number
  ) => T
): T => {
  const { module, scratch } = ctx;
  const entries = Object.entries(assets ?? {}).filter(
    (entry): entry is [string, SkData] =>
      entry[1] !== null && entry[1] !== undefined
  );
  const names: number[] = [];
  const buffers: number[] = [];
  const lengths: number[] = [];
  // A document or a font can be megabytes: each has its own block rather
  // than a part of the scratch, which would keep that size.
  const copy = (bytes: Uint8Array) => {
    const buffer = module._malloc(Math.max(bytes.length, 1));
    buffers.push(buffer);
    module.HEAPU8.set(bytes, buffer);
    return buffer;
  };
  try {
    const source = copy(document);
    for (const [name, data] of entries) {
      const bytes = JsiSkData.fromValue(data);
      lengths.push(bytes.length);
      copy(bytes);
      names.push(scratch.text(name));
    }
    return fn(
      source,
      scratch.uint32s(names),
      scratch.uint32s(buffers.slice(1)),
      scratch.uint32s(lengths),
      entries.length
    );
  } finally {
    buffers.forEach((buffer) => module._free(buffer));
  }
};

/** A FontMgr or a TypefaceFontProvider (which is one), or 0 for none. */
const fontMgrOf = (fontMgr: SkFontMgr | null | undefined) => {
  if (fontMgr === null || fontMgr === undefined) {
    return 0;
  }
  const typename: string = fontMgr.__typename__;
  if (typename !== "FontMgr" && typename !== "TypefaceFontProvider") {
    throw new Error("Expected FontMgr but got different type");
  }
  return HostObject.fromValue(fontMgr);
};

export class JsiSkSVGFactory extends Host implements SVGFactory {
  constructor(ctx: WebContext) {
    super(ctx);
  }

  MakeFromData(
    data: SkData,
    fontMgr?: SkFontMgr | null,
    assets?: Record<string, SkData | null>
  ): SkSVG {
    return this.make(JsiSkData.fromValue(data), fontMgr, assets);
  }

  MakeFromString(
    str: string,
    fontMgr?: SkFontMgr | null,
    assets?: Record<string, SkData | null>
  ): SkSVG {
    return this.make(encoder.encode(str), fontMgr, assets);
  }

  private make(
    svg: Uint8Array,
    fontMgr: SkFontMgr | null | undefined,
    assets: Record<string, SkData | null> | undefined
  ): SkSVG {
    const { module, scratch } = this.ctx;
    const manager = fontMgrOf(fontMgr);
    scratch.reset();
    const pointer = withAssets(
      this.ctx,
      svg,
      assets,
      (bytes, names, data, lengths, n) =>
        module._sk_svg_make(bytes, svg.length, manager, names, data, lengths, n)
    );
    // As on native: a SkiaDecodeError for what is not an SVG.
    if (pointer === 0) {
      throw new SkiaDecodeError(
        "SVG: the document is not an SVG Skia can read",
        "svg"
      );
    }
    return new JsiSkSVG(this.ctx, pointer);
  }
}

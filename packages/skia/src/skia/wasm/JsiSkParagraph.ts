import type {
  SkCanvas,
  SkRect,
  SkRectWithDirection,
  SkParagraph,
  SkPath,
  LineMetrics,
  ParagraphExtendedVisitor,
  ParagraphVisitorInfo,
} from "../types";

import type { WebContext } from "./Host";
import { HostObject } from "./Host";
import type { JsiSkCanvas } from "./JsiSkCanvas";
import { JsiSkFont } from "./JsiSkFont";
import { JsiSkPath } from "./JsiSkPath";
import { JsiSkPoint } from "./JsiSkPoint";
import { JsiSkRect } from "./JsiSkRect";

/** A `skwasm::ParagraphObject*` (see rn_paragraph.cpp in skia-wasm). */
export class JsiSkParagraph
  extends HostObject<"Paragraph">
  implements SkParagraph
{
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "Paragraph", (p) =>
      ctx.module._sk_rn_paragraph_delete(p)
    );
  }

  private get p() {
    return HostObject.fromValue(this);
  }

  // Height, maximum width, minimum and maximum intrinsic widths, longest
  // line.
  private metric(index: number) {
    const at = this.ctx.module._sk_rn_paragraph_metrics(this.p) >> 2;
    return this.ctx.module.HEAPF32[at + index];
  }

  getHeight() {
    return this.metric(0);
  }

  getMaxWidth() {
    return this.metric(1);
  }

  getMinIntrinsicWidth() {
    return this.metric(2);
  }

  getMaxIntrinsicWidth() {
    return this.metric(3);
  }

  getLongestLine() {
    return this.metric(4);
  }

  layout(width: number) {
    this.ctx.module._sk_rn_paragraph_layout(this.p, width);
  }

  paint(canvas: SkCanvas, x: number, y: number) {
    this.ctx.module._sk_rn_paragraph_paint(
      this.p,
      HostObject.fromValue(canvas as JsiSkCanvas),
      x,
      y
    );
  }

  getGlyphPositionAtCoordinate(x: number, y: number) {
    return this.ctx.module._sk_rn_paragraph_position_at(this.p, x, y);
  }

  getRectsForRange(start: number, end: number): SkRect[] {
    return this.boxes(
      this.ctx.module._sk_rn_paragraph_rects_for_range(this.p, start, end),
      4
    ).map((b) => new JsiSkRect(this.ctx, b[0], b[1], b[2], b[3]));
  }

  getRectsForPlaceholders(): SkRectWithDirection[] {
    return this.boxes(
      this.ctx.module._sk_rn_paragraph_rects_for_placeholders(this.p),
      5
    ).map((b) => ({
      rect: new JsiSkRect(this.ctx, b[0], b[1], b[2], b[3]),
      direction: b[4],
    }));
  }

  getLineMetrics(): LineMetrics[] {
    return this.boxes(
      this.ctx.module._sk_rn_paragraph_line_metrics(this.p),
      12
    ).map((l) => ({
      startIndex: l[0],
      endIndex: l[1],
      endExcludingWhitespaces: l[2],
      endIncludingNewline: l[3],
      isHardBreak: l[4] !== 0,
      ascent: l[5],
      descent: l[6],
      height: l[7],
      width: l[8],
      left: l[9],
      baseline: l[10],
      lineNumber: l[11],
    }));
  }

  getPath(lineNumber: number): SkPath | null {
    const path = this.ctx.module._sk_rn_paragraph_path(this.p, lineNumber);
    return path === 0 ? null : new JsiSkPath(this.ctx, path);
  }

  extendedVisit(visitor: ParagraphExtendedVisitor): void {
    const { module } = this.ctx;
    const list = module._sk_rn_paragraph_visit(this.p) >> 2;
    const fonts = module._sk_rn_paragraph_visit_fonts() >> 2;
    // Copies: the visitor may call into wasm.
    const heap = module.HEAPF32;
    const values = heap.slice(list + 1, list + 1 + valuesLength(heap, list));
    let font = fonts;
    const runs: [number, ParagraphVisitorInfo | null][] = [];
    for (let i = 0, entry = 0; entry < heap[list]; entry++) {
      const lineNumber = values[i++];
      if (values[i++] === 0) {
        runs.push([lineNumber, null]);
        continue;
      }
      const count = values[i++];
      const info: ParagraphVisitorInfo = {
        font: new JsiSkFont(this.ctx, module.HEAPU32[font++]),
        origin: new JsiSkPoint(this.ctx, values[i], values[i + 1]),
        advance: { width: values[i + 2], height: values[i + 3] },
        flags: values[i + 4],
        glyphs: [],
        positions: [],
        bounds: [],
        utf8Starts: [],
      };
      i += 5;
      for (let g = 0; g < count; g++, i += 8) {
        info.glyphs.push(values[i]);
        info.positions.push(
          new JsiSkPoint(this.ctx, values[i + 1], values[i + 2])
        );
        info.bounds.push(
          JsiSkRect.fromLTRB(
            this.ctx,
            values[i + 3],
            values[i + 4],
            values[i + 5],
            values[i + 6]
          )
        );
        info.utf8Starts.push(values[i + 7]);
      }
      runs.push([lineNumber, info]);
    }
    runs.forEach(([lineNumber, info]) => visitor(lineNumber, info));
  }

  // A list of the form count, then `size` numbers per item.
  private boxes(pointer: number, size: number) {
    const heap = this.ctx.module.HEAPF32;
    const at = pointer >> 2;
    const result: number[][] = [];
    for (let i = 0; i < heap[at]; i++) {
      const start = at + 1 + i * size;
      result.push(Array.from(heap.subarray(start, start + size)));
    }
    return result;
  }
}

// The number of values after the count of a visit list.
const valuesLength = (heap: Float32Array, list: number) => {
  let i = list + 1;
  for (let entry = 0; entry < heap[list]; entry++) {
    i++;
    if (heap[i++] !== 0) {
      i += 6 + heap[i] * 8;
    }
  }
  return i - (list + 1);
};

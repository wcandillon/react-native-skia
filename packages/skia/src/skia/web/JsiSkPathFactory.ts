import type {
  InputRRect,
  PathCommand,
  PathOp,
  SkFont,
  SkPath,
  SkPoint,
  SkRect,
  StrokeOpts,
} from "../types";
import type { PathFactory } from "../types/Path/PathFactory";
import { SkiaDecodeError } from "../types/Errors";

import type { WebContext } from "./Host";
import { Host, HostObject } from "./Host";
import { JsiSkPath, argumentCount } from "./JsiSkPath";
import { JsiSkPathBuilder } from "./JsiSkPathBuilder";

const pinT = (t: number) => Math.min(Math.max(t, 0), 1);

const PathVerbNames = ["move", "line", "quad", "conic", "cubic", "close"];

export class JsiSkPathFactory extends Host implements PathFactory {
  constructor(ctx: WebContext) {
    super(ctx);
  }

  private get m() {
    return this.ctx.module;
  }

  /** A new path made with a builder. */
  private build(edit: (builder: JsiSkPathBuilder) => void): SkPath {
    const builder = new JsiSkPathBuilder(this.ctx, this.m._sk_path_new());
    edit(builder);
    return builder.detach();
  }

  Make(): SkPath {
    return new JsiSkPath(this.ctx, this.m._sk_path_new());
  }

  MakeFromSVGString(str: string): SkPath {
    this.ctx.scratch.reset();
    const path = JsiSkPath.orNull(
      this.ctx,
      this.m._sk_path_from_svg(this.ctx.scratch.text(str))
    );
    if (path === null) {
      throw new SkiaDecodeError(
        `MakeFromSVGString: invalid SVG path string "${
          str.length > 64 ? str.slice(0, 64) + "..." : str
        }"`,
        "path"
      );
    }
    return path;
  }

  MakeFromOp(one: SkPath, two: SkPath, op: PathOp) {
    return JsiSkPath.orNull(
      this.ctx,
      this.m._sk_path_op(
        HostObject.fromValue(one),
        HostObject.fromValue(two),
        op
      )
    );
  }

  // A command that does not fit is a TypeError naming it, as on native.
  MakeFromCmds(cmds: PathCommand[]): SkPath {
    const data: number[] = [];
    cmds.forEach((cmd, i) => {
      if (cmd.length < 1) {
        throw new TypeError(`MakeFromCmds: command ${i} is an empty array`);
      }
      const verb = cmd[0];
      const count = argumentCount[verb];
      if (count === undefined) {
        throw new TypeError(
          `MakeFromCmds: command ${i} has an unknown verb ${verb}`
        );
      }
      if (cmd.length < 1 + count) {
        throw new TypeError(
          `MakeFromCmds: command ${i} (${PathVerbNames[verb]}) needs ${count} numbers, got ${cmd.length - 1}`
        );
      }
      for (let j = 0; j <= count; j++) {
        data.push(cmd[j]);
      }
    });
    this.ctx.scratch.reset();
    const path = JsiSkPath.orNull(
      this.ctx,
      this.m._sk_path_from_commands(this.ctx.scratch.floats(data), data.length)
    );
    if (path === null) {
      throw new TypeError("MakeFromCmds: invalid path commands");
    }
    return path;
  }

  MakeFromText(text: string, x: number, y: number, font: SkFont) {
    this.ctx.scratch.reset();
    return new JsiSkPath(
      this.ctx,
      this.m._sk_path_from_text(
        this.ctx.scratch.text(text),
        x,
        y,
        HostObject.fromValue(font)
      )
    );
  }

  Rect(rect: SkRect, isCCW?: boolean) {
    return this.build((b) => b.addRect(rect, isCCW));
  }

  Oval(rect: SkRect, isCCW?: boolean, startIndex?: number) {
    return this.build((b) => b.addOval(rect, isCCW, startIndex));
  }

  Circle(x: number, y: number, r: number) {
    return this.build((b) => b.addCircle(x, y, r));
  }

  RRect(rrect: InputRRect, isCCW?: boolean) {
    return this.build((b) => b.addRRect(rrect, isCCW));
  }

  Line(p1: SkPoint, p2: SkPoint) {
    return this.build((b) => b.moveTo(p1.x, p1.y).lineTo(p2.x, p2.y));
  }

  Polygon(points: SkPoint[], close: boolean) {
    return this.build((b) => b.addPoly(points, close));
  }

  // Native defaults: a butt cap, a miter join, a miter limit of 4 and a width
  // of 0, a hairline, which has no outline (null).
  Stroke(srcPath: SkPath, opts?: StrokeOpts) {
    return JsiSkPath.orNull(
      this.ctx,
      this.m._sk_path_stroke_rn(
        HostObject.fromValue(srcPath),
        opts?.width ?? 0,
        opts?.cap ?? 0,
        opts?.join ?? 0,
        opts?.miter_limit ?? 4,
        opts?.precision ?? 1
      )
    );
  }

  Trim(srcPath: SkPath, start: number, end: number, isComplement: boolean) {
    const startT = pinT(start);
    const stopT = pinT(end);
    const path = HostObject.fromValue(srcPath);
    if (startT <= 0 && stopT >= 1 && !isComplement) {
      return new JsiSkPath(this.ctx, this.m._sk_path_copy(path));
    }
    return JsiSkPath.orNull(
      this.ctx,
      this.m._sk_path_trim_rn(path, startT, stopT, isComplement ? 1 : 0)
    );
  }

  Simplify(srcPath: SkPath) {
    return JsiSkPath.orNull(
      this.ctx,
      this.m._sk_path_simplify(HostObject.fromValue(srcPath))
    );
  }

  Dash(srcPath: SkPath, on: number, off: number, phase: number) {
    return JsiSkPath.orNull(
      this.ctx,
      this.m._sk_path_dash(HostObject.fromValue(srcPath), on, off, phase)
    );
  }

  AsWinding(srcPath: SkPath) {
    return JsiSkPath.orNull(
      this.ctx,
      this.m._sk_path_as_winding(HostObject.fromValue(srcPath))
    );
  }

  // `start` weighted by `weight`, `end` by 1 - weight.
  Interpolate(start: SkPath, end: SkPath, weight: number) {
    return start.interpolate(end, weight);
  }
}

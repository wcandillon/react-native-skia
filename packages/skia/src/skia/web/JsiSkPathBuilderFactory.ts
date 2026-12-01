import type { PathBuilderFactory, SkPath } from "../types";

import type { WebContext } from "./Host";
import { Host, HostObject } from "./Host";
import { JsiSkPathBuilder } from "./JsiSkPathBuilder";

export class JsiSkPathBuilderFactory
  extends Host
  implements PathBuilderFactory
{
  constructor(ctx: WebContext) {
    super(ctx);
  }

  Make() {
    return new JsiSkPathBuilder(this.ctx, this.ctx.module._sk_path_new());
  }

  MakeFromPath(path: SkPath) {
    return new JsiSkPathBuilder(
      this.ctx,
      this.ctx.module._sk_path_copy(HostObject.fromValue(path))
    );
  }
}

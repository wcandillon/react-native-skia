import type { SkShader } from "../types";

import type { WebContext } from "./Host";
import { RefHostObject } from "./Host";

export class JsiSkShader extends RefHostObject<"Shader"> implements SkShader {
  constructor(ctx: WebContext, pointer: number) {
    super(ctx, pointer, "Shader");
  }
}

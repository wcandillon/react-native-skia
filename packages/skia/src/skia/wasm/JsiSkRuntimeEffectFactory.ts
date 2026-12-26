import { lastError } from "skia-wasm";

import type { RuntimeEffectFactory } from "../types/RuntimeEffect/RuntimeEffectFactory";
import { SkSLCompilationError } from "../types/Errors";
import { describeSkSLErrors, parseSkSLErrorText } from "../web/SkSLErrorText";

import type { WebContext } from "./Host";
import { Host } from "./Host";
import { JsiSkRuntimeEffect } from "./JsiSkRuntimeEffect";

export class JsiSkRuntimeEffectFactory
  extends Host
  implements RuntimeEffectFactory
{
  constructor(ctx: WebContext) {
    super(ctx);
  }

  // As on native, SkSL that does not compile throws an SkSLCompilationError
  // with the errors, located in the source.
  Make(sksl: string) {
    const { scratch, module } = this.ctx;
    scratch.reset();
    const effect = module._sk_runtime_effect_make(scratch.text(sksl), 0);
    if (effect === 0) {
      const messages = parseSkSLErrorText(lastError(module));
      throw new SkSLCompilationError(describeSkSLErrors(messages), messages);
    }
    return new JsiSkRuntimeEffect(this.ctx, effect);
  }
}

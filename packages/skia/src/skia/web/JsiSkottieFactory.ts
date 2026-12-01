import type { SkData, SkottieFactory } from "../types";
import { SkiaDecodeError } from "../types/Errors";

import type { WebContext } from "./Host";
import { Host } from "./Host";
import { JsiSkottieAnimation } from "./JsiSkottieAnimation";
import { withAssets } from "./JsiSkSVGFactory";

const encoder = new TextEncoder();

export class JsiSkottieFactory extends Host implements SkottieFactory {
  constructor(ctx: WebContext) {
    super(ctx);
  }

  /** Fonts and images of the animation come from `assets`, by name. */
  Make(json: string, assets?: Record<string, SkData>) {
    const { module, scratch } = this.ctx;
    scratch.reset();
    const source = encoder.encode(json);
    const pointer = withAssets(
      this.ctx,
      source,
      assets,
      (bytes, names, data, lengths, n) =>
        module._sk_skottie_make(bytes, source.length, names, data, lengths, n)
    );
    if (pointer === 0) {
      throw new SkiaDecodeError(
        "Skottie.Make: the JSON is not a Lottie animation Skottie can read",
        "skottie"
      );
    }
    return new JsiSkottieAnimation(this.ctx, pointer);
  }
}

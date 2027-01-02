import type { Skia as SkiaWasm, WasmModule } from "skia-wasm";
import { Scratch, lastError } from "skia-wasm";

import type { SkJSIInstance } from "../types";
import { BlendMode } from "../types/Paint/BlendMode";
import { SkiaError, SkiaValidationError } from "../types/Errors";

/**
 * The web API runs on skia-wasm: Skia Graphite on the page's WebGPU device,
 * compiled to WebAssembly. A wrapper holds the number that the exports of the
 * module know its object by.
 */
export class WebContext {
  private _scratch: Scratch | null = null;

  // `sk` may be missing (a server render imports the API without loading
  // skia-wasm): only a call into wasm needs it.
  //
  // `codecs` is for Node: whether images encode, and decode, with the codecs of
  // skia-wasm (see Codecs.ts).
  constructor(
    readonly sk: SkiaWasm,
    readonly codecs = false
  ) {}

  private loaded() {
    if (this.sk === undefined) {
      throw new Error(
        "[react-native-skia] skia-wasm is not loaded: call LoadSkiaWeb() first."
      );
    }
    return this.sk;
  }

  get module(): WasmModule {
    return this.loaded().module;
  }

  get device(): GPUDevice {
    return this.loaded().device;
  }

  /** Whether Skia draws on the CPU: there is no device, nor textures. */
  get cpu() {
    return this.loaded().backend === "cpu";
  }

  get scratch() {
    if (this._scratch === null) {
      this._scratch = new Scratch(this.module);
    }
    return this._scratch;
  }

  /** The last error of the module, as an Error to throw. */
  error(fallback = "Skia failed") {
    const message = lastError(this.module);
    return new Error(message === "" ? fallback : message);
  }

  /** Throws the last error of the module when a call returned 0. */
  check<T extends number>(result: T, fallback?: string): T {
    if (result === 0) {
      throw this.error(fallback);
    }
    return result;
  }
}

export const throwNotImplementedOnRNWeb = <T>(): T => {
  if (typeof jest !== "undefined") {
    return jest.fn() as unknown as T;
  }
  throw new SkiaError(
    "Not implemented on React Native Web",
    "NotSupportedError"
  );
};

/**
 * For what the web cannot do yet: encoding images, and decoding them
 * synchronously (they decode with the browser's decoders, asynchronously).
 */
export const throwNotAvailableOnWeb = <T>(what: string, instead = ""): T => {
  throw new SkiaError(
    `${what} is not available on the web yet.${instead === "" ? "" : ` ${instead}`}`,
    "NotSupportedError"
  );
};

/**
 * A blend mode for the entry points that take an SkBlendMode rather than a
 * paint (the MakeBlend factories). The custom blend modes only go through a
 * paint, so they - and any other out of range value - are rejected, as on
 * native (CustomBlendModes.h).
 */
export const toBlendMode = (mode: number) => {
  if (!Number.isInteger(mode) || mode < 0 || mode > BlendMode.Luminosity) {
    throw new SkiaValidationError(`Unsupported blend mode: ${mode}`);
  }
  return mode;
};

export abstract class Host {
  readonly ctx: WebContext;

  constructor(ctx: WebContext) {
    this.ctx = ctx;
    // React's development build enumerates the properties of a changed prop,
    // and the context holds views of the whole WebAssembly heap.
    Object.defineProperty(this, "ctx", { enumerable: false });
  }
}

type Release = (pointer: number) => void;

// The safety net: a wrapper that was never disposed frees its object when it
// is collected.
const registry = new FinalizationRegistry<{
  release: Release;
  pointer: number;
}>((held) => held.release(held.pointer));

/** A JS value of the API (a matrix, a rect): no wasm object behind it. */
export abstract class BaseHostObject<N extends string>
  extends Host
  implements SkJSIInstance<N>
{
  readonly __typename__: N;

  constructor(ctx: WebContext, typename: N) {
    super(ctx);
    this.__typename__ = typename;
  }

  dispose() {
    this[Symbol.dispose]();
  }

  [Symbol.dispose](): void {}
}

/**
 * A wrapper of a wasm object. `pointer` is what the exports take (a pointer,
 * or a handle of the store for an image); `release` frees it, null for an
 * object the wrapper borrows. Disposing twice is a no-op: the renderer and
 * the user may both dispose an object.
 */
export abstract class HostObject<N extends string> extends BaseHostObject<N> {
  pointer: number;
  /**
   * Whether the wrapper stands for no object: what Skia represents as null (a
   * text blob without glyphs, a blur of 0), and not a failure.
   */
  empty: boolean;
  private readonly release: Release | null;

  constructor(
    ctx: WebContext,
    pointer: number,
    typename: N,
    release: Release | null,
    empty = false
  ) {
    super(ctx, typename);
    if (pointer === 0 && !empty) {
      throw ctx.error(`Skia did not create the ${typename}`);
    }
    this.pointer = pointer;
    this.empty = empty;
    this.release = release;
    if (release !== null && !empty) {
      registry.register(this, { release, pointer }, this);
    }
  }

  /** The pointer of a wrapper, for a call into wasm. */
  static fromValue(value: SkJSIInstance<string>): number {
    const { pointer, empty, __typename__ } = value as HostObject<string>;
    if (typeof pointer !== "number") {
      throw new Error(`Expected a ${__typename__} of the web API.`);
    }
    if (pointer === 0) {
      throw new Error(
        `The ${__typename__} ${empty ? "is empty" : "was disposed"}.`
      );
    }
    return pointer;
  }

  /** The same for an optional value: 0 is none, or an empty wrapper. */
  static fromValueOrNull(
    value: SkJSIInstance<string> | null | undefined
  ): number {
    return value === null ||
      value === undefined ||
      (value as HostObject<string>).empty
      ? 0
      : HostObject.fromValue(value);
  }

  [Symbol.dispose](): void {
    if (this.pointer !== 0 && this.release !== null) {
      registry.unregister(this);
      this.release(this.pointer);
    }
    this.pointer = 0;
    this.empty = false;
  }
}

/** A reference counted Skia object: its wrapper holds one reference. */
export abstract class RefHostObject<N extends string> extends HostObject<N> {
  constructor(ctx: WebContext, pointer: number, typename: N, empty = false) {
    super(ctx, pointer, typename, (p) => ctx.module._sk_unref(p), empty);
  }
}

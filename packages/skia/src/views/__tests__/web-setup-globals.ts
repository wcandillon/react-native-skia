// What skia-wasm's bindings need that jsdom does not have. Import it before
// anything that loads skia-wasm (the bindings make an encoder on load).
import { TextDecoder, TextEncoder } from "util";

Object.assign(globalThis, { TextDecoder, TextEncoder });

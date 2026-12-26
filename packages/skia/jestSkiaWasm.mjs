/**
 * Loads skia-wasm on Dawn's bindings for Node (the `webgpu` npm package) into
 * `target.SkiaWasm`: React Native Skia's web API in a jest environment.
 */
import fs from "fs";
import { createRequire } from "module";

const require = createRequire(import.meta.url);

// Dawn lives as long as what create() returns: keep it.
let gpu;

export const loadSkiaWasmOnDawn = async (target) => {
  const { create, globals } = await import("webgpu");
  // GPUBufferUsage and the classes, which the glue of Emscripten looks for.
  Object.assign(target, globals);
  Object.assign(globalThis, globals);
  gpu = gpu ?? create([]);
  const adapter = await gpu.requestAdapter();
  if (!adapter) {
    throw new Error("[react-native-skia] Dawn found no GPU for the tests.");
  }
  const device = await adapter.requestDevice();
  const { Skia } = await import("skia-wasm");
  const { default: factory } = await import("skia-wasm/skia-wasm.js");
  const wasmBinary = fs.readFileSync(
    require.resolve("skia-wasm/skia-wasm.wasm")
  );
  target.SkiaWasm = await Skia.init({
    device,
    module: () => factory({ wasmBinary }),
  });
};

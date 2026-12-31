/// <reference types="@webgpu/types" />
import fs from "fs";

import type { Skia as SkiaWasm } from "skia-wasm";

// Dawn lives as long as what create() returns. If that is collected while a
// device is in use, the process crashes.
let gpu: GPU | undefined;

const describe = (e: unknown) => (e instanceof Error ? e.message : String(e));

const cpuHint =
  "Or call LoadSkiaHeadless() without a backend, to draw with CanvasKit on the CPU: it needs neither.";

// The packages are optional: only the graphite backend needs them.
const importPackages = async () => {
  try {
    const [webgpu, { Skia }, { default: factory }] = await Promise.all([
      import("webgpu"),
      import("skia-wasm"),
      import("skia-wasm/skia-wasm.js"),
    ]);
    return { webgpu, Skia, factory };
  } catch (e) {
    throw new Error(
      "[react-native-skia] The graphite backend needs the packages skia-wasm and webgpu, on Node 22.12 or later: " +
        `install them with "npm install skia-wasm webgpu". ${cpuHint} (${describe(e)})`
    );
  }
};

/**
 * skia-wasm (Skia Graphite compiled to WebAssembly) on Dawn's WebGPU for Node
 * (the webgpu package).
 */
export const loadSkiaWasm = async (): Promise<SkiaWasm> => {
  const { webgpu, Skia, factory } = await importPackages();
  // GPUBufferUsage and the classes, which the glue of Emscripten looks for.
  Object.assign(globalThis, webgpu.globals);
  gpu = gpu ?? webgpu.create([]);
  const adapter = await gpu.requestAdapter();
  if (!adapter) {
    throw new Error(
      "[react-native-skia] The graphite backend found no GPU. On a Linux machine without one, install a software Vulkan driver: " +
        `apt-get install -y mesa-vulkan-drivers. ${cpuHint}`
    );
  }
  const device = await adapter.requestDevice();
  const wasmBinary = fs.readFileSync(
    require.resolve("skia-wasm/skia-wasm.wasm")
  );
  return Skia.init({ device, module: () => factory({ wasmBinary }) });
};

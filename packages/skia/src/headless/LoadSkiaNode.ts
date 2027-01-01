/// <reference types="@webgpu/types" />
import fs from "fs";

import type { Skia as SkiaWasm } from "skia-wasm";

// Dawn lives as long as what create() returns. If that is collected while a
// device is in use, the process crashes.
let gpu: GPU | undefined;

const describe = (e: unknown) => (e instanceof Error ? e.message : String(e));

const cpuHint =
  "Or call LoadSkiaCPUHeadless(), which draws on the CPU and only needs skia-wasm.";

// The packages are optional: only headless programs need them.
const importSkiaWasm = async (caller: string) => {
  try {
    const [{ Skia }, { default: factory }] = await Promise.all([
      import("skia-wasm"),
      import("skia-wasm/skia-wasm.js"),
    ]);
    const wasmBinary = fs.readFileSync(
      require.resolve("skia-wasm/skia-wasm.wasm")
    );
    return { Skia, module: () => factory({ wasmBinary }) };
  } catch (e) {
    throw new Error(
      `[react-native-skia] ${caller}() needs the package skia-wasm, on Node 22.12 or later: ` +
        `install it with "npm install skia-wasm". (${describe(e)})`
    );
  }
};

const importWebGPU = async () => {
  try {
    return await import("webgpu");
  } catch (e) {
    throw new Error(
      "[react-native-skia] LoadSkiaHeadless() needs the package webgpu, on Node 22.12 or later: " +
        `install it with "npm install webgpu". ${cpuHint} (${describe(e)})`
    );
  }
};

/** skia-wasm on the CPU: without a GPU, nor the webgpu package. */
export const loadSkiaWasmOnCPU = async (): Promise<SkiaWasm> => {
  const { Skia, module } = await importSkiaWasm("LoadSkiaCPUHeadless");
  return Skia.initCPU({ module });
};

/**
 * skia-wasm (Skia Graphite compiled to WebAssembly) on Dawn's WebGPU for Node
 * (the webgpu package).
 */
export const loadSkiaWasm = async (): Promise<SkiaWasm> => {
  const { Skia, module } = await importSkiaWasm("LoadSkiaHeadless");
  const webgpu = await importWebGPU();
  // GPUBufferUsage and the classes, which the glue of Emscripten looks for.
  Object.assign(globalThis, webgpu.globals);
  gpu = gpu ?? webgpu.create([]);
  const adapter = await gpu.requestAdapter();
  if (!adapter) {
    throw new Error(
      "[react-native-skia] LoadSkiaHeadless() found no GPU. On a Linux machine without one, install a software Vulkan driver: " +
        `apt-get install -y mesa-vulkan-drivers. ${cpuHint}`
    );
  }
  const device = await adapter.requestDevice();
  return Skia.init({ device, module });
};

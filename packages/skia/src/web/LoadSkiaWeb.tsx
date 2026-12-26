/// <reference types="@webgpu/types" />
import { Skia as SkiaWasm } from "skia-wasm";
import factory from "skia-wasm/skia-wasm.js";

declare global {
  /** skia-wasm on the device of the page, once LoadSkiaWeb() resolved. */
  var SkiaWasm: SkiaWasm;
}

export interface LoadSkiaWebOptions {
  /**
   * The device Skia draws with. Defaults to one requested from
   * navigator.gpu: React Native Skia draws with WebGPU on the web.
   */
  device?: GPUDevice;
  /**
   * Where a file of skia-wasm is, given its name ("skia-wasm.wasm"). By
   * default the module looks next to skia-wasm.js.
   */
  locateFile?: (file: string) => string;
  /** The bytes of skia-wasm.wasm, where they cannot be fetched (Node). */
  wasmBinary?: ArrayBuffer | ArrayBufferView;
}

const requestDevice = async () => {
  const gpu = typeof navigator !== "undefined" ? navigator.gpu : undefined;
  if (gpu === undefined) {
    throw new Error(
      "[react-native-skia] React Native Skia draws with WebGPU on the web, and this browser has none (navigator.gpu is undefined). WebGPU ships in Chrome 113+, Edge 113+, Safari 26+ and Firefox 141+."
    );
  }
  const adapter = await gpu.requestAdapter();
  if (adapter === null) {
    throw new Error(
      "[react-native-skia] WebGPU found no GPU adapter on this device."
    );
  }
  return adapter.requestDevice();
};

const load = async (opts: LoadSkiaWebOptions) => {
  const device = opts.device ?? (await requestDevice());
  const { locateFile, wasmBinary } = opts;
  return SkiaWasm.init({
    device,
    module: () =>
      factory({
        wasmBinary,
        locateFile: locateFile ? (file: string) => locateFile(file) : undefined,
      }),
  });
};

let sharedPromise: Promise<SkiaWasm> | undefined;

export const LoadSkiaWeb = async (opts: LoadSkiaWebOptions = {}) => {
  if (global.SkiaWasm !== undefined) {
    return;
  }
  sharedPromise = sharedPromise ?? load(opts);
  try {
    global.SkiaWasm = await sharedPromise;
  } catch (e) {
    sharedPromise = undefined;
    throw e;
  }
};

// We keep this function for backward compatibility
export const LoadSkia = LoadSkiaWeb;

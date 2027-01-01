import type { ReactNode } from "react";

import type { Skia as SkiaApi, SkSurface } from "../skia/types";
import { JsiSkApi } from "../skia/web";
import { SkiaSGRoot } from "../sksg/Reconciler";

export * from "../renderer/components";
export * from "../skia/types";

type Backend = "Graphite" | "the CPU";

let Skia: SkiaApi | undefined;
let loading: { backend: Backend; api: Promise<SkiaApi> } | undefined;

// Imported on demand: skia-wasm and webgpu are optional.
const loadApi = async (backend: Backend) => {
  const { loadSkiaWasm, loadSkiaWasmOnCPU } = await import("./LoadSkiaNode");
  const sk = await (backend === "Graphite"
    ? loadSkiaWasm()
    : loadSkiaWasmOnCPU());
  const { JsiSkApi: makeApi } = await import("../skia/wasm");
  return makeApi(sk, { codecs: true });
};

const load = async (backend: Backend) => {
  // Without loading, Skia comes from LoadSkiaWeb(): see getSkia().
  const current = loading?.backend ?? (Skia ? "CanvasKit" : undefined);
  if (current !== undefined && current !== backend) {
    throw new Error(
      `[react-native-skia] Can't load ${backend}: this program already uses ${current}.`
    );
  }
  if (Skia !== undefined) {
    return;
  }
  const attempt = loading ?? { backend, api: loadApi(backend) };
  loading = attempt;
  try {
    const api = await attempt.api;
    // Calls made at the same time share one API.
    Skia = Skia ?? api;
  } catch (e) {
    // Let a later call retry, with the other backend too.
    if (loading === attempt) {
      loading = undefined;
    }
    throw e;
  }
};

/**
 * Loads Skia for Node: Skia Graphite, the backend of native platforms, through
 * WebGPU. It needs the packages skia-wasm and webgpu, and a GPU or a software
 * Vulkan driver. Await it before anything else of this module. Calling it
 * again is a no-op.
 *
 * It throws when Graphite can't run, and never switches to the CPU by itself:
 * the two don't draw exactly the same pixels.
 */
export const LoadSkiaHeadless = () => load("Graphite");

/**
 * Loads Skia for Node, in place of LoadSkiaHeadless(), to draw on the CPU: it
 * only needs the package skia-wasm, and no GPU.
 */
export const LoadSkiaCPUHeadless = () => load("the CPU");

const getSkia = () => {
  if (Skia === undefined) {
    // Programs that call LoadSkiaWeb() themselves.
    if (global.CanvasKit === undefined || loading !== undefined) {
      throw new Error(
        "[react-native-skia] Skia is not loaded: await LoadSkiaHeadless() first."
      );
    }
    Skia = JsiSkApi(global.CanvasKit);
  }
  return Skia;
};

export const makeOffscreenSurface = (width: number, height: number) =>
  getSkia().Surface.MakeOffscreen(width, height);

export const getSkiaExports = () => ({ Skia: getSkia() });

export const drawOffscreen = async (surface: SkSurface, element: ReactNode) => {
  const root = new SkiaSGRoot(getSkia());
  await root.render(element);
  const canvas = surface.getCanvas();
  root.drawOnCanvas(canvas);
  root.unmount();
  surface.flush();
  return surface.makeImageSnapshot();
};

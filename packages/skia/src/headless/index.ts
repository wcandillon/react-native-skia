import type { ReactNode } from "react";

import type { Skia as SkiaApi, SkSurface } from "../skia/types";
import { JsiSkApi } from "../skia/web";
import { SkiaSGRoot } from "../sksg/Reconciler";

export * from "../renderer/components";
export * from "../skia/types";

type Backend = "Graphite" | "CanvasKit";

let Skia: SkiaApi | undefined;
let loading: { backend: Backend; api: Promise<SkiaApi> } | undefined;

// Imported on demand: the packages of Graphite are optional, and a program
// only needs one of the two backends.
const loadGraphite = async () => {
  const { loadSkiaWasm } = await import("./LoadSkiaNode");
  const sk = await loadSkiaWasm();
  const { JsiSkApi: makeApi } = await import("../skia/wasm");
  return makeApi(sk, { codecs: true });
};

const loadCanvasKit = async () => {
  const { LoadSkiaWeb } = await import("../web/LoadSkiaWeb");
  await LoadSkiaWeb();
  return JsiSkApi(global.CanvasKit);
};

const load = async (backend: Backend, loadApi: () => Promise<SkiaApi>) => {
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
  const attempt = loading ?? { backend, api: loadApi() };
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
 * It throws when Graphite can't run, and never switches to CanvasKit by
 * itself: the two don't draw exactly the same pixels.
 */
export const LoadSkiaHeadless = () => load("Graphite", loadGraphite);

/**
 * Loads CanvasKit in place of Graphite: it draws on the CPU, and needs neither
 * a GPU nor another package.
 */
export const LoadSkiaViaCanvasKitHeadless = () =>
  load("CanvasKit", loadCanvasKit);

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

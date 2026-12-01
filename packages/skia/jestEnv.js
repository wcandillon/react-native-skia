/* eslint-disable import/no-default-export */
// eslint-disable-next-line import/no-extraneous-dependencies
import { TestEnvironment } from "jest-environment-node";

import { loadSkiaWasmOnDawn } from "./jestSkiaWasm.mjs";

/**
 * A test environment with Skia: skia-wasm (what React Native Skia draws with
 * on the web) on a GPUDevice of Dawn's bindings for Node, the `webgpu` npm
 * package, which has to be installed next to react-native-skia.
 */
export default class SkiaEnvironment extends TestEnvironment {
  constructor(config, context) {
    super(config, context);
  }

  async setup() {
    await super.setup();
    await loadSkiaWasmOnDawn(this.global);
  }

  async teardown() {}

  getVmContext() {
    return super.getVmContext();
  }
}

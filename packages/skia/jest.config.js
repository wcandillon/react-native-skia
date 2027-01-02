// SKIA_BACKEND=wasm runs the tests on skia-wasm (Skia Graphite compiled to
// WebAssembly) on Dawn's bindings for Node, instead of CanvasKit. The web
// does not draw with it yet: see src/skia/wasm.
// SKIA_BACKEND=cpu runs them on skia-wasm without a GPU, as
// LoadSkiaCPUHeadless() does.
const CPU = process.env.SKIA_BACKEND === "cpu";
const WASM = CPU || process.env.SKIA_BACKEND === "wasm";

// Tests of one backend only.
const canvasKitOnly = [
  "<rootDir>/src/skia/web/__tests__/",
  "<rootDir>/src/web/__tests__/",
  "<rootDir>/src/views/__tests__/",
  "<rootDir>/src/mock/__tests__/",
  "<rootDir>/src/headless/__tests__/MissingPackages",
];
const wasmOnly = [
  "<rootDir>/src/skia/wasm/__tests__/",
  "<rootDir>/src/headless/__tests__/Graphite",
];

// Tests that need a GPU.
const gpuOnly = ["<rootDir>/src/headless/__tests__/Graphite"];

module.exports = {
  preset: "ts-jest",
  testEnvironment: "node",
  // Ignore lib folder - contains build artifacts and should
  // not be probed for tests
  modulePathIgnorePatterns: [
    "<rootDir>/lib",
    "(setup)|(setup.(ts|tsx))$|globalSetup.ts|globalTeardown.ts|MockDeclaration.ts",
  ],
  transform: {
    "^.+\\.(ts|tsx)$": ["ts-jest", { tsconfig: "./tsconfig.test.json" }],
    // skia-wasm and webgpu are ES modules (see jest/esm-to-cjs.js).
    "node_modules/(skia-wasm/dist/lib|webgpu)/.+\\.js$":
      "<rootDir>/jest/esm-to-cjs.js",
  },
  transformIgnorePatterns: ["/node_modules/(?!(webgpu|skia-wasm)/)"],
  testPathIgnorePatterns: [
    "/node_modules/",
    // Helpers of the tests, not tests.
    "/__tests__/(LoadSkiaNode|TestSkia|webPage)\\.ts$",
    ...(WASM ? canvasKitOnly : wasmOnly),
    ...(CPU ? gpuOnly : []),
  ],
  // The source reads __DEV__, which react-native defines (its jest preset
  // sets it to true as well).
  globals: { __DEV__: true },
  // Each test file loads skia-wasm on a Dawn device of its own, which a
  // worker does not give back: workers past this limit are replaced.
  ...(WASM ? { workerIdleMemoryLimit: "1GB" } : {}),
  globalSetup: "<rootDir>/src/__tests__/globalSetup.ts",
  globalTeardown: "<rootDir>/src/__tests__/globalTeardown.ts",
};

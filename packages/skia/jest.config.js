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
    "^.+\\.(ts|tsx)$": [
      "ts-jest",
      {
        tsconfig: "./tsconfig.test.json",
        // TS_JEST_DIAGNOSTICS=false runs the tests without type checking them.
        diagnostics: process.env.TS_JEST_DIAGNOSTICS !== "false",
      },
    ],
    // skia-wasm and webgpu are ES modules (see jest/esm-to-cjs.js).
    "node_modules/(skia-wasm/dist/lib|webgpu)/.+\\.js$":
      "<rootDir>/jest/esm-to-cjs.js",
  },
  // Helpers of the tests, not tests.
  testPathIgnorePatterns: [
    "/node_modules/",
    "/__tests__/(LoadSkiaNode|TestImages)\\.ts$",
  ],
  transformIgnorePatterns: ["/node_modules/(?!(webgpu|skia-wasm)/)"],
  // The source reads __DEV__, which react-native defines (its jest preset
  // sets it to true as well).
  globals: { __DEV__: true },
  globalSetup: "<rootDir>/src/__tests__/globalSetup.ts",
  globalTeardown: "<rootDir>/src/__tests__/globalTeardown.ts",
};
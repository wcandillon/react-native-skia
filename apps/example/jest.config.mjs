const config = {
  moduleFileExtensions: ["ts", "tsx", "js", "jsx", "json", "node"],
  moduleNameMapper: {
    "^.+.(css|styl|less|sass|scss|png|jpg|ttf|otf|woff|woff2)$":
      "jest-transform-stub",
    "^react-native$": "<rootDir>/../../node_modules/react-native",
  },
  modulePathIgnorePatterns: ["<rootDir>/lib/typescript", "setup.(ts|tsx)$"],
  testPathIgnorePatterns: ["<rootDir>/e2e/"],
  testEnvironment: "react-native-skia/jestEnv.js",
  setupFilesAfterEnv: [
    "react-native-skia/jestSetup.js",
    "react-native-webgpu/jestSetup.js",
    "react-native-gesture-handler/jestSetup.js",
    "<rootDir>/jestSetup.js",
  ],
  preset: "@react-native/jest-preset",
  resolver: "react-native-reanimated/jest/resolver",
  transform: {
    // skia-wasm and webgpu are ES modules: see react-native-skia/jest/esm-to-cjs.js.
    "node_modules/(skia-wasm/dist/lib|webgpu)/.+\\.js$":
      "react-native-skia/jest/esm-to-cjs.js",
  },
  transformIgnorePatterns: [
    "node_modules/(?!(@react-native|react-native|react-native.*|@?react-navigation.*|three|skia-wasm|webgpu)/)",
  ],
};

export default config;

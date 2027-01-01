#!/usr/bin/env node

// npx react-native-skia render drawing.tsx: see src/headless/cli.ts.
require("../lib/commonjs/headless/cli").main(process.argv.slice(2));

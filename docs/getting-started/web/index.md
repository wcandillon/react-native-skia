# Web Support

[Read on the web](https://wcandillon.github.io/react-native-skia/docs/getting-started/web/)

React Native Skia runs in the browser via [CanvasKit](https://skia.org/docs/user/modules/canvaskit/), a WebAssembly (WASM) build of Skia.
The CanvasKit WASM file, which is 2.9MB when gzipped, is loaded asynchronously.
Despite its considerable size, it offers flexibility in determining when and how Skia loads, giving you full control over the user experience.
On the Web, Skia renders with WebGL: Graphite and the [WebGPU interop](https://wcandillon.github.io/react-native-skia/docs/webgpu/index.md) are only available on native platforms.

We support direct integration with [Expo](https://wcandillon.github.io/react-native-skia/docs/getting-started/web/index.md#expo) and [Remotion](https://wcandillon.github.io/react-native-skia/docs/getting-started/web/index.md#remotion).
Additionally, you'll find manual installation steps for any webpack projects.

It should also be mentioned that React Native Skia can be used on projects without the need to install React Native Web.

## Expo

### Automatic configuration

For new Expo Router projects, we recommend using the Expo Skia template which sets up web support automatically:

```bash
yarn create expo-app my-app -e with-skia
# or
npx create-expo-app my-app -e with-skia
```

This template includes the proper configuration for web support out of the box, so you don't need to manually configure loading methods.

<Callout type="info">
The template currently installs React Native Skia v2 (`@shopify/react-native-skia`).
To move the project to v3, follow the [migration guide](https://wcandillon.github.io/react-native-skia/docs/getting-started/migration/index.md).
</Callout>

<video width="61%" autoPlay loop muted playsInline>
  <source src="https://firebasestorage.googleapis.com/v0/b/start-react-native.appspot.com/o/expo-template2.mp4?alt=media&token=cdc13f16-9c5a-488a-b5d6-19d11f3e1842" type="video/mp4" />
</video>

### Manual configuration

Use the `setup-skia-web` script to ensure that the `canvaskit.wasm` file is accessible within your Expo project's public folder.
If you're [loading CanvasKit from a CDN](https://wcandillon.github.io/react-native-skia/docs/getting-started/web/index.md#using-a-cdn), running the `setup-skia-web` script is unnecessary.

```bash
$ npx expo install react-native-skia
$ yarn setup-skia-web
```

Run `yarn setup-skia-web` each time you upgrade the `react-native-skia` package.
Consider incorporating it into your `postinstall` script for convenience.

After setup, choose your method to [Load Skia](https://wcandillon.github.io/react-native-skia/docs/getting-started/web/index.md#loading-skia).

For existing projects using Expo Router, you can use [code-splitting](https://wcandillon.github.io/react-native-skia/docs/getting-started/web/index.md#using-code-splitting) or [deferred component registration](https://wcandillon.github.io/react-native-skia/docs/getting-started/web/index.md#using-deferred-component-registration).
If you wish to use deferred component registration with Expo Router, you need to create your own `main` property in `package.json`.
For instance, if you've created `index.tsx` and `index.web.tsx` in your root directory, update your `package.json` accordingly:
```diff
-  "main": "expo-router/entry",
+  "main": "index",
```

Below is an example of `index.web.tsx`:

```tsx
import '@expo/metro-runtime';
import { App } from 'expo-router/build/qualified-entry';
import { renderRootComponent } from 'expo-router/build/renderRootComponent';

import { LoadSkiaWeb } from 'react-native-skia/lib/module/web';

LoadSkiaWeb().then(async () => {
  renderRootComponent(App);
});
```

For the `index.tsx` file, directly invoke `renderRootComponent(App)`.

## Remotion

Follow these [installation steps](https://remotion.dev/skia) to use React Native Skia with Remotion.

## Loading Skia

Ensure Skia is fully loaded and initialized before importing the Skia module.
Two methods facilitate Skia's loading:
* `<WithSkiaWeb />` for code-splitting, delaying the loading of Skia-importing components.
* `LoadSkiaWeb()` to defer root component registration until Skia loads.

### Using Code-Splitting

The `<WithSkiaWeb>` component utilizes [code splitting](https://reactjs.org/docs/code-splitting.html) to preload Skia.
The following example demonstrates preloading Skia before rendering the `MySkiaComponent`:

```tsx
import React from 'react';
import { Text } from "react-native";
import { WithSkiaWeb } from "react-native-skia/lib/module/web";

export default function App() {
  return (
    <WithSkiaWeb
      // import() uses the default export of MySkiaComponent.tsx
      getComponent={() => import("@/components/MySkiaComponent")}
      fallback={<Text>Loading Skia...</Text>}
    />
  );
}
```

<Callout type="info">
When using expo router in dev mode you cannot load components that are inside the app directory, as they will get evaluated by the router before CanvasKit is loaded.
Make sure the component to load lies outside the 'app' directory.
</Callout>

### Using Deferred Component Registration

The `LoadSkiaWeb()` function facilitates Skia's loading prior to the React app's initiation.
Below is an `index.web.js` example:

```tsx
import { LoadSkiaWeb } from "react-native-skia/lib/module/web";

LoadSkiaWeb().then(async () => {
  const App = (await import("./src/App")).default;
  AppRegistry.registerComponent("Example", () => App);
});
```

## Using a CDN

Below, CanvasKit loads via code-splitting from a CDN.
It is critical that the CDN-hosted CanvasKit version aligns with React Native Skia's requirements.

```tsx
import { WithSkiaWeb } from "react-native-skia/lib/module/web";
import { version } from 'canvaskit-wasm/package.json';

export default function App() {
  return (
    <WithSkiaWeb
      opts={{ locateFile: (file) => `https://cdn.jsdelivr.net/npm/canvaskit-wasm@${version}/bin/full/${file}` }}
      getComponent={() => import("./MySkiaComponent")}
    />
  );
}
```

Alternatively, use deferred component registration:

```tsx
import { LoadSkiaWeb } from "react-native-skia/lib/module/web";
import { version } from 'canvaskit-wasm/package.json';

LoadSkiaWeb({
  locateFile: (file) => `https://cdn.jsdelivr.net/npm/canvaskit-wasm@${version}/bin/full/${file}`
}).then(async () => {
  const App = (await import("./src/App")).default;
  AppRegistry.registerComponent("Example", () => App);
});
```

### Verifying the CanvasKit binary

In development, React Native Skia checks that the `canvaskit.wasm` file it downloads matches the CanvasKit version it bundles, and fails with a descriptive error if it doesn't.
Pass `verifyWasm: false` to `LoadSkiaWeb` or `WithSkiaWeb` to disable the check, or `verifyWasm: true` to also run it in production.

## WebGL Contexts

Browsers limit the number of live WebGL contexts per page (16 in Chrome, which then evicts the oldest one with the warning `Too many active WebGL contexts. Oldest context will be lost.`).
React Native Skia stays well under that limit on its own: every `Canvas` on the page and every surface made with `Skia.Surface.MakeOffscreen()` draws through one shared WebGL context.
A page can hold as many canvases as it likes, and the snapshot of any canvas or offscreen surface can be drawn by any other.

```tsx
import { View } from 'react-native';
import { Canvas, Fill } from "react-native-skia";

export default function App() {
  return (
    <View style={{ flex: 1 }}>
      {
        // 40 Skia canvases, one WebGL context
        new Array(40).fill(0).map((_, i) => (
          <Canvas key={i} style={{ width: 100, height: 100 }}>
            <Fill color="lightblue" />
          </Canvas>
        ))
      }
    </View>
  );
}
```

The `__destroyWebGLContextAfterRender` prop of earlier versions is deprecated and does nothing.

If the browser ever takes the shared context away (a GPU reset), the canvases repaint once it is restored.
An offscreen surface created before the loss is gone with it: its methods throw, and a new surface has to be made.

## Unsupported Features

The following React Native Skia APIs are currently unsupported on React Native Web.
To request these features, please submit [a feature request on GitHub](https://github.com/wcandillon/react-native-skia/issues/new/choose).

**Unsupported**

* `PathEffectFactory.MakeSum()`
* `PathEffectFactory.MakeCompose()`
* `PathFactory.MakeFromText()`
* `ShaderFilter`

## Manual webpack Installation

To enable React Native Skia on Web using webpack, three key actions are required:

- Ensure the `canvaskit.wasm` file is accessible to the build system.
- Configure the build system to resolve the `fs` and `path` node modules, achievable via the [node polyfill plugin](https://www.npmjs.com/package/node-polyfill-webpack-plugin).
- Update aliases for `react-native-reanimated` and the React Native asset registry (`react-native/asset-registry` and `react-native/Libraries/Image/AssetRegistry`) so webpack can do the bundle.

Here is an example webpack v5 configuration accommodating React Native Skia:

```tsx
import fs from "fs";
import { sources } from "webpack";
import NodePolyfillPlugin from "node-polyfill-webpack-plugin";

const newConfiguration = {
  ...currentConfiguration,
  plugins: [
    ...currentConfiguration.plugins,
    // 1. Ensure wasm file availability
    new (class CopySkiaPlugin {
      apply(compiler) {
        compiler.hooks.thisCompilation.tap("AddSkiaPlugin", (compilation) => {
          compilation.hooks.processAssets.tapPromise(
            {
              name: "copy-skia",
              stage: compiler.webpack.Compilation.PROCESS_ASSETS_STAGE_ADDITIONAL,
            },
            async () => {
              const src = require.resolve("canvaskit-wasm/bin/full/canvaskit.wasm");
              if (!compilation.getAsset(src)) {
                compilation.emitAsset("/canvaskit.wasm", new sources.RawSource(await fs.promises.readFile(src)));
              }
            }
          );
        });
      }
    })(),
    // 2. Polyfill fs and path modules

    new NodePolyfillPlugin()
  ],
  alias: {
    ...currentConfiguration.alias,
    // 3. Suppress reanimated module warning
    // This assumes Reanimated is installed, if not you can use false.
    "react-native-reanimated/package.json": require.resolve(
      "react-native-reanimated/package.json"
    ),
    "react-native-reanimated": require.resolve("react-native-reanimated"),
    // 4. Skip the React Native asset registry, which only Metro populates
    "react-native/asset-registry": false,
    "react-native/Libraries/Image/AssetRegistry": false,
  },
}
```

Finally, proceed to [load Skia](https://wcandillon.github.io/react-native-skia/docs/getting-started/web/index.md#loading-skia).

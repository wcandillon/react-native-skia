# Migrating to v3

[Read on the web](https://wcandillon.github.io/react-native-skia/docs/getting-started/migration/)

React Native Skia v3 renders with Skia Graphite on iOS, Android, macOS, Mac Catalyst, tvOS.
Graphite is Skia's new GPU backend. In React Native Skia it runs on [Dawn](https://dawn.googlesource.com/dawn), Google's WebGPU implementation, which uses Metal on Apple platforms and Vulkan on Android.

[Video](https://www.youtube.com/watch?v=L-PNQi1nBSA)

<Callout type="info" title="[Staying on v2]">
v2 is still maintained. It renders with OpenGL ES on Android and has lower version requirements: it runs on Android devices below API level 26 or without Vulkan, and it supports Android TV and Expo Go.
If you need any of these, stay on v2 (`yarn add react-native-skia@2`) and use the [v2 documentation](https://wcandillon.github.io/react-native-skia/v2/).
</Callout>

The drawing API is the same as in v2: components, hooks, shaders, and the imperative `Skia` API all work as before.
What changes is the package name, the platform requirements, a few `Canvas` props, and how failures are reported.
Most apps migrate in four steps, and one more applies to apps that play videos, draw camera frames, or snapshot views:

1. [Rename the package](https://wcandillon.github.io/react-native-skia/docs/getting-started/migration/index.md#1-rename-the-package)
2. [Check the platform requirements](https://wcandillon.github.io/react-native-skia/docs/getting-started/migration/index.md#2-check-the-platform-requirements)
3. [Update the Canvas props](https://wcandillon.github.io/react-native-skia/docs/getting-started/migration/index.md#3-update-the-canvas-props)
4. [Replace the removed APIs](https://wcandillon.github.io/react-native-skia/docs/getting-started/migration/index.md#4-replace-the-removed-apis)
5. [Handle errors](https://wcandillon.github.io/react-native-skia/docs/getting-started/migration/index.md#5-handle-errors)

## 1. Rename the package

The package is now published as `react-native-skia`. `@shopify/react-native-skia` stops at version 2.14.
If your project already depends on `react-native-skia` (2.15), skip to the [next step](https://wcandillon.github.io/react-native-skia/docs/getting-started/migration/index.md#2-check-the-platform-requirements).

```sh
yarn remove @shopify/react-native-skia
yarn add react-native-skia
```

Then update the imports, including the deep imports used on [Web](https://wcandillon.github.io/react-native-skia/docs/getting-started/web/index.md) and in [headless](https://wcandillon.github.io/react-native-skia/docs/getting-started/headless/index.md) mode:

```diff
- import { Canvas, Circle } from "@shopify/react-native-skia";
- import { LoadSkiaWeb } from "@shopify/react-native-skia/lib/module/web";
+ import { Canvas, Circle } from "react-native-skia";
+ import { LoadSkiaWeb } from "react-native-skia/lib/module/web";
```

The following command rewrites every import of a git repository in one go:

```sh
git grep -l "@shopify/react-native-skia" -- '*.ts' '*.tsx' '*.js' '*.jsx' \
  | xargs perl -pi -e 's#\@shopify/react-native-skia#react-native-skia#g'
```

The Jest configuration references the package by name as well:

```diff
// jest.config.js
module.exports = {
-  testEnvironment: "@shopify/react-native-skia/jestEnv.js",
-  setupFilesAfterEnv: ["@shopify/react-native-skia/jestSetup.js"],
+  testEnvironment: "react-native-skia/jestEnv.js",
+  setupFilesAfterEnv: ["react-native-skia/jestSetup.js"],
  transformIgnorePatterns: [
-    "node_modules/(?!(react-native|react-native.*|@react-native.*|@?react-navigation.*|@shopify/react-native-skia)/)"
+    "node_modules/(?!(react-native|react-native.*|@react-native.*|@?react-navigation.*|react-native-skia)/)"
  ],
};
```

<Callout type="warning">
Do not install `@shopify/react-native-skia` and `react-native-skia` side by side: both ship the same native module.
A library that imports from `@shopify/react-native-skia` needs a release that targets `react-native-skia` before you can use it with v3.
</Callout>

## 2. Check the platform requirements

### Android

v3 requires Android API level 26 or above and renders with Vulkan instead of OpenGL ES.
React Native projects default to a lower `minSdkVersion`, so raise it in `android/build.gradle`:

```groovy
buildscript {
    ext {
        minSdkVersion = 26
    }
}
```

Vulkan 1.1 is a hard requirement: the library's manifest declares `android.hardware.vulkan.version` as a required feature, which merges into your app's manifest.
The Play Store then stops serving your app to devices without Vulkan 1.1 (older hardware, some TV boxes).
This is a change in distribution compared to v2, which rendered with OpenGL ES on every device.
On a device without Vulkan the app still runs: `Skia.gpu.isAvailable` is false and canvases stay blank.
See [the Vulkan section of the installation guide](https://wcandillon.github.io/react-native-skia/docs/getting-started/installation/index.md#vulkan) for the details and how to opt out of the declaration.

### iOS, tvOS, and macOS

The minimum deployment targets are iOS 15.1, tvOS 15.1, and macOS 14.0.
Run `pod install` again after upgrading to install the binary preparation phase. Apple binaries are fetched during the Xcode build from the release pinned in `react-native-skia/binaries.json`; headers remain in `react-native-skia`. Cached downloads are separated by release and checksum.

### Expo

Expo Go bundles the native code of v2, so v3 needs a [development build](https://docs.expo.dev/develop/development-builds/introduction/):

```sh
npx expo install react-native-skia expo-build-properties
npx expo run:ios
npx expo run:android
```

Use [expo-build-properties](https://docs.expo.dev/versions/latest/sdk/build-properties/) to raise the Android `minSdkVersion`:

```json
{
  "expo": {
    "plugins": [
      ["expo-build-properties", { "android": { "minSdkVersion": 26 } }]
    ]
  }
}
```

### Android TV

Android TV is not available with Graphite. It remains supported on v2.

### React Native WebGPU

If your app also uses [react-native-webgpu](https://github.com/wcandillon/react-native-webgpu), both packages now link the same copy of Dawn.
The native build fails with a Dawn version mismatch error if they were built against different Dawn releases: upgrade both packages together.
In exchange, Skia and WebGPU can now share a device and textures without any copy (see [WebGPU](https://wcandillon.github.io/react-native-skia/docs/webgpu/index.md)).

## 3. Update the Canvas props

Four props of `<Canvas>` were removed, and one changed:

| Prop | Replacement |
|:--|:--|
| `debug` | None, remove the prop. |
| `colorSpace` | Kept, with `"display-p3"` in place of `"p3"`. By default, the canvas picks its [color space](https://wcandillon.github.io/react-native-skia/docs/canvas/overview/index.md#color-space) itself: Display P3 on Apple devices with a wide color gamut display (the default of v2), sRGB everywhere else. `colorSpace="srgb"` renders in sRGB there too, like in v2. |
| `androidWarmup` | None, remove the prop. To control how the canvas is composited on Android, see the [Android rendering options](https://wcandillon.github.io/react-native-skia/docs/canvas/overview/index.md#android-rendering-options). |
| `opaque` | `android.opaque`: the prop only ever applied to Android, where it is now one of the options of the backing view, applied in place. A canvas that relied on `opaque` to get a `SurfaceView` asks for it with `android={{ backingView: "SurfaceView" }}`, see the [Android rendering options](https://wcandillon.github.io/react-native-skia/docs/canvas/overview/index.md#android-rendering-options). |
| `onSize` | `onLayout`, the view prop: the size of the canvas is the one of its layout. Write the layout into your shared value, see [canvas size](https://wcandillon.github.io/react-native-skia/docs/canvas/overview/index.md#canvas-size). |

The `NativeSkiaViewProps` type was removed as well.
Early v3 releases named the Android backing view with `android.surfaceType` and derived its default from `opaque`; `android.backingView` replaces it, with `TextureView` as the default whatever the opacity.

## 4. Replace the removed APIs

Native buffers (camera and video frames) and view snapshots are now produced by [React Native WebGPU](https://wcandillon.github.io/react-native-webgpu/), and Skia only wraps the textures it renders them into.
The following APIs were removed in favor of it:

| Removed | Replacement |
|:--|:--|
| `Skia.Video()` and `useVideo()` | A video library built on React Native WebGPU, such as [`@azzapp/react-native-skia-video`](https://github.com/AzzappApp/react-native-skia-video), whose frames are copied into a texture that Skia draws. See [playing a video](https://wcandillon.github.io/react-native-skia/docs/webgpu/index.md#playing-a-video). |
| `Skia.NativeBuffer.MakeFromImage()` | Export the image as a WebGPU texture with `Skia.Image.MakeGPUTextureFromImage()`. See [exporting an image](https://wcandillon.github.io/react-native-skia/docs/webgpu/index.md#exporting-an-image). |
| `Skia.NativeBuffer.MakeTestBuffer()` | React Native WebGPU's `createTestVideoFrame()`. |
| `Skia.NativeBuffer.Release()` | `NativeVideoFrame.release()`: React Native WebGPU owns the buffers it hands out. |
| `Skia.Image.MakeImageFromNativeTextureUnstable()` | `Skia.Image.MakeFromGPUTexture(texture)`, which takes a WebGPU texture. See [WebGPU](https://wcandillon.github.io/react-native-skia/docs/webgpu/index.md). |
| `image.getNativeTextureUnstable()` and `surface.getNativeTextureUnstable()` | `Skia.Image.MakeGPUTextureFromImage()` and `Skia.Surface.MakeFromGPUTexture()`: textures are shared as WebGPU textures. |
| `makeImageFromView()` and `Skia.Image.MakeImageFromViewTag()` | React Native WebGPU's `queue.drawElementImageToTexture()` draws the view into a texture, which `Skia.Image.MakeFromGPUTexture()` wraps. The snapshot is a GPU image, and on iOS and Android 13+ it never leaves the GPU. See [view snapshots](https://wcandillon.github.io/react-native-skia/docs/webgpu/index.md#view-snapshots). |
| `Skia.Image.MakeImageFromNativeBuffer(pointer)` on native platforms | React Native WebGPU's `copyExternalImageToTexture()` renders the frame into a texture, which `Skia.Image.MakeFromGPUTexture()` wraps. See [native buffers](https://wcandillon.github.io/react-native-skia/docs/webgpu/index.md#native-buffers). The method remains on Web as `Skia.Image.MakeFromNativeBuffer()`, where it takes a `CanvasImageSource`. |
| `ref.current.makeImageSnapshotAsync()` on a `Canvas` | `makeImageSnapshot()`: with Graphite the snapshot is taken on the calling thread and returns a GPU image. Encoding it or reading its pixels is asynchronous. See [snapshots](https://wcandillon.github.io/react-native-skia/docs/canvas/overview/index.md#getting-a-canvas-snapshot). |
| `image.encodeToBytes()`, `image.encodeToBase64()`, `image.readPixels()` and `canvas.readPixels()` returning their result | They return a promise of it: the pixels are read back from the GPU and encoded off the calling thread. `encodeToBytes()` and `encodeToBase64()` reject instead of throwing. See [GPU and CPU images](https://wcandillon.github.io/react-native-skia/docs/images/index.md#gpu-and-cpu-images). |
| `useCanvasSize()` returning `{ ref, size }` | It returns `{ size, onLayout }` and no longer takes a ref: pass `onLayout` to the canvas instead of `ref`, and `size` follows every layout change instead of being measured once. Keep `useCanvasRef()` for the ref: its `size` property reads the layout synchronously. See [canvas size](https://wcandillon.github.io/react-native-skia/docs/canvas/overview/index.md#canvas-size). |

`<SkiaPictureView picture={picture} />` was removed as well. Draw the picture in a canvas instead, which renders it the same way:

```diff
- <SkiaPictureView style={style} picture={picture} />
+ <Canvas style={style}>
+   <Picture picture={picture} />
+ </Canvas>
```

Its `mode="continuous"` prop has no replacement: to animate the picture, pass a shared value to `picture` (see [pictures](https://wcandillon.github.io/react-native-skia/docs/shapes/pictures/index.md)).

A few methods were renamed so that the name says whether the result lives on the CPU or on the GPU: "raster" is a CPU surface or image, "texture" a GPU one (see [GPU and CPU images](https://wcandillon.github.io/react-native-skia/docs/images/index.md#gpu-and-cpu-images)).
`Skia.Surface.MakeOffscreen()`, which creates a GPU surface, keeps its name.

| Renamed | New name |
|:--|:--|
| `Skia.Surface.Make(width, height)` | `Skia.Surface.MakeRaster(width, height)`: a CPU surface. |
| `Skia.Image.MakeImage(info, data, bytesPerRow)` | `Skia.Image.MakeRaster(info, data, bytesPerRow)`: a CPU image. |
| `image.makeNonTextureImage()` | `image.makeRasterImage()`: it resolves to the CPU copy and rejects when the readback fails instead of returning `null`. There is no synchronous readback, in a worklet either: `await` it, or chain `then()`. |

Factory methods no longer repeat the name of their namespace: `Skia.Image.MakeImageFromEncoded()` is now `Skia.Image.MakeFromEncoded()`, in line with `Skia.Surface.MakeFromGPUTexture()` or `Skia.SVG.MakeFromString()`.

| Renamed | New name |
|:--|:--|
| `Skia.Image.MakeImageFromEncoded()` | `Skia.Image.MakeFromEncoded()` |
| `Skia.Image.MakeImageFromGPUTexture()` | `Skia.Image.MakeFromGPUTexture()` |
| `Skia.Image.MakeImageFromNativeBuffer()` (Web only) | `Skia.Image.MakeFromNativeBuffer()` |
| `Skia.Image.MakeRasterImage()` | `Skia.Image.MakeRaster()` |
| `Skia.AnimatedImage.MakeAnimatedImageFromEncoded()` | `Skia.AnimatedImage.MakeFromEncoded()` |
| `Skia.Picture.MakePicture()` | `Skia.Picture.Make()` |
| `Skia.Typeface.MakeFreeTypeFaceFromData()` | `Skia.Typeface.MakeFromData()` |
| `Skia.ColorFilter.MakeLumaColorFilter()` | `Skia.ColorFilter.MakeLuma()` |

## 5. Handle errors

React Native Skia now reports failures the way WebGPU does: a factory that fails throws an error with a name instead of returning `null`, and `null` is only ever a result (see [Errors](https://wcandillon.github.io/react-native-skia/docs/errors/index.md)).
A `null` check after one of these factories becomes a `try`/`catch`, or goes away where the input is trusted:

| Factory | v2 | v3 |
|:--|:--|:--|
| `Skia.Image.MakeFromEncoded()`, `Skia.AnimatedImage.MakeFromEncoded()` | `null` | Throws a `SkiaDecodeError`. |
| `Skia.SVG.MakeFromData()`, `Skia.SVG.MakeFromString()` | `null` | Throws a `SkiaDecodeError`. |
| `Skia.Typeface.MakeFromData()` | `null` | Throws a `SkiaDecodeError`. |
| `Skia.Skottie.Make()` | `null` on native, an `Error` on the web | Throws a `SkiaDecodeError`. |
| `Skia.Picture.Make(bytes)` | `undefined`, and an empty picture for `null` | Throws a `SkiaDecodeError`; `Skia.Picture.MakeEmpty()` makes an empty picture. `Make` also takes an `SkData`. |
| `Skia.Path.MakeFromSVGString()` | `null` on the web, an `Error` on native | Throws a `SkiaDecodeError`. |
| `Skia.Path.MakeFromCmds()` | `null`, with a console message | Throws a `TypeError` naming the command. |
| `Skia.RuntimeEffect.Make()` | `null` on the web, an `Error` on native | Throws an `SkSLCompilationError`, whose `messages` locate each error in the source. |
| `Skia.Image.MakeRaster()` | `null` | Throws a `SkiaValidationError`. |
| `Skia.PathEffect.MakeLine2D()`, `MakePath1D()`, `MakePath2D()`, `MakeDash()`, `MakeDiscrete()` | `null`, or an effect that drew nothing | Throws a `SkiaValidationError`. |
| `picture.serialize()` | `null` | Throws a `SkiaInternalError`. |
| `Skia.Surface.MakeOffscreen()`, `Skia.Surface.MakeRaster()` | `null` | Throws a `SkiaValidationError` for a size below 1x1 (or, for a GPU surface, larger than the GPU's largest texture), a `SkiaOutOfMemoryError` when there is no memory for it, and a `SkiaGPUUnavailableError` without a GPU. While the GPU device is lost, `MakeOffscreen()` returns a surface that draws nothing, like WebGPU does. |
| `surface.makeImageSnapshot(bounds)` | A null image when `bounds` lie outside of the surface | Throws a `SkiaValidationError`; an `outputImage` keeps its content. |
| `Skia.Image.MakeFromGPUTexture()`, `Skia.Surface.MakeFromGPUTexture()`, `Skia.Image.MakeGPUTextureFromImage()`, `image.makeTextureImage()`, `ref.current.makeImageSnapshot()` | A plain `Error` | Throws a `TypeError` for an argument that is not a texture, a `SkiaValidationError` for a texture without the usage it needs (or a canvas that is not mounted), a `SkiaOutOfMemoryError` when there is no GPU memory. While the GPU device is lost, they make objects that draw nothing instead of throwing. |
| `Skia.Data.fromBase64()` | An `Error` | Throws a `SkiaValidationError`. |

```diff
  const effect = Skia.RuntimeEffect.Make(source);
- if (!effect) {
-   throw new Error("Couldn't compile the shader");
- }
```

The promises resolve with their result or reject with a named error; none resolves `null`:

| Promise | v2 | v3 |
|:--|:--|:--|
| `image.readPixels()`, `canvas.readPixels()` | `null` when nothing could be read | Rejects with a named error: an `AbortError` when the GPU device is lost before the image is read back, a `SkiaValidationError` for an image info that describes no pixels (or a canvas that records a picture), a `SkiaInternalError` when the read fails. A rectangle entirely outside the image resolves to zeros. |
| `image.encodeToBytes()`, `image.encodeToBase64()`, `image.makeRasterImage()` | A plain `Error` | Rejects with an `AbortError`, a `SkiaValidationError` (a format there is no encoder for) or a `SkiaInternalError`. |
| `Skia.Data.fromURI()` | A plain `Error`; a missing file on the web resolved to the error page | Rejects with a `TypeError` when a remote resource cannot be loaded, as `fetch` does, and with an error named `NotFoundError` when there is nothing at the uri. |

`Skia.PathEffect.MakeCorner(0)` still returns `null`: a radius of zero has no effect, and `<CornerPathEffect r={0} />` now draws the path as is instead of throwing.

The loading hooks (`useImage()`, `useSVG()`, `useTypeface()`, `useFont()`, `useAnimatedImage()`, `useData()`) still return `null` until loaded and when loading fails, and pass the error the factory raised to `onError`: a `SkiaDecodeError` for bytes that cannot be decoded (it was a generic `Could not load data`).
`useFonts()` takes an `onError(error, familyName)` as well, called for each font that does not load; the provider holds the fonts that did.
Without `onError`, the error is logged.

## What is new

### Rendering off the JS and UI threads

In v2, `<Canvas>` drew its frames on the UI thread.
In v3, the scene is recorded once per React commit that changes it, and a dedicated native thread pool replays it into a Graphite frame whenever its content changes.
The UI thread only applies the animated values, it no longer draws.
Nothing changes in your code: see [how frames are produced](https://wcandillon.github.io/react-native-skia/docs/canvas/overview/index.md#how-frames-are-produced).

### Textures can be used from any thread

With Ganesh, a GPU texture belonged to the Skia context of the thread that created it, which is why v2 created textures on the UI thread.
With Graphite, GPU-backed images are shared: an image created on the JS thread can be drawn by any canvas and from any worklet runtime.
The [texture hooks](https://wcandillon.github.io/react-native-skia/docs/animations/textures/index.md) work as before.

### SkiaGraphiteView

[`SkiaGraphiteView`](https://wcandillon.github.io/react-native-skia/docs/canvas/graphite/index.md) is a view that you drive frame by frame from any JavaScript runtime: the JS thread, the Reanimated UI runtime, or a dedicated worklet runtime.

### WebGPU interop

With [react-native-webgpu](https://github.com/wcandillon/react-native-webgpu) installed, Skia and WebGPU share the same GPU device.
You can draw a WebGPU texture in a Skia canvas, or draw with Skia into a texture that WebGPU samples, without any copy. This also works with three.js: see [WebGPU](https://wcandillon.github.io/react-native-skia/docs/webgpu/index.md).

### High bit depth on Android

The [`highBitDepth`](https://wcandillon.github.io/react-native-skia/docs/canvas/overview/index.md#high-bit-depth) prop is now supported on Android, where it renders into a 10-bit surface.

## Troubleshooting

**The Android build fails after upgrading.**
Check that `minSdkVersion` is 26 or above, then clean the native build (`cd android && ./gradlew clean`).

**The iOS build fails after upgrading.**
Run `pod install` again so CocoaPods picks up the new binary packages.

**The build reports a Dawn version mismatch.**
`react-native-skia` and `react-native-webgpu` were built against different Dawn releases. Upgrade both to their latest versions.

**The app does not run in Expo Go.**
Expo Go ships the native code of v2. Use a development build.

**Screenshot tests report differences.**
Graphite is a different renderer than Ganesh, and its output can differ slightly. Review the differences and update your reference images.

If you run into an issue that is not listed here, please [open an issue](https://github.com/wcandillon/react-native-skia/issues/new/choose).

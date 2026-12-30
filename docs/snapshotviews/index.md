# Snapshot Views

[Read on the web](https://wcandillon.github.io/react-native-skia/docs/snapshotviews/)

`makeImageFromView()` was removed in React Native Skia v3.
View snapshots are taken by [React Native WebGPU](https://wcandillon.github.io/react-native-webgpu/api/draw-element-image-to-texture), which draws any React Native view into a texture with `queue.drawElementImageToTexture()`; `Skia.Image.MakeFromGPUTexture()` then wraps that texture into a Skia image, without any copy.

See [View snapshots](https://wcandillon.github.io/react-native-skia/docs/webgpu/index.md#view-snapshots) for a complete example, and the [migration guide](https://wcandillon.github.io/react-native-skia/docs/getting-started/migration/index.md#4-replace-the-removed-apis) for the other APIs that moved to React Native WebGPU.

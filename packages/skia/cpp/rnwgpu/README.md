# Shared with React Native WebGPU

The files in this directory are copies of `packages/webgpu/cpp/rnwgpu/` in
[react-native-webgpu](https://github.com/wcandillon/react-native-webgpu), byte
for byte, namespace included. They are the code the two libraries share around
the Dawn device they both drive:

- `DawnBlobCache`: the cache Dawn keeps its compiled shaders and pipeline
  caches in across launches.
- `DawnEventPump`: the thread that asks Dawn about a device's work in flight,
  so that nothing has to wait in Dawn for it (on Vulkan a wait there holds up
  every submit).
- `api/GPUFeatures.h` gives `Skia.getGpuCapabilities()` and the imported
  WebGPU device the same feature names. The mapping is tested in
  `packages/webgpu/src/__tests__/FeatureNames.spec.ts`.

Change a file in react-native-webgpu first, where its tests are
(`packages/webgpu/tests/cpp`), then copy it here. A diff between the two
directories is the check that nothing drifted.

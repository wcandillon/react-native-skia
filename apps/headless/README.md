Renders React Native Skia drawings in Node: with Skia Graphite through [skia-wasm](https://github.com/wcandillon/skia-wasm) and [webgpu](https://github.com/dawn-gpu/node-webgpu), or on the CPU with skia-wasm alone.
See the [documentation](https://wcandillon.github.io/react-native-skia/docs/getting-started/headless/).

## Commands

**Install Dependencies**

```console
yarn install
```

**Run**

Writes `hello-world.png`, or the file given as an argument:

```console
yarn start
yarn start --cpu
```

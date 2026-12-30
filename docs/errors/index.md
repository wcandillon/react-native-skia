# Errors

[Read on the web](https://wcandillon.github.io/react-native-skia/docs/errors/)

React Native Skia reports failures the way WebGPU does: a call that fails throws an error with a name, a promise that fails rejects with one, and `null` is only ever a result, never a failure.

## The rules

| Situation | Outcome |
| --- | --- |
| A wrong argument type, a missing argument | Throws a `TypeError` |
| Data that cannot be decoded, parsed or compiled | Throws a `SkiaDecodeError` or an `SkSLCompilationError` |
| A GPU or CPU allocation that fails | Throws a `SkiaOutOfMemoryError` or a `SkiaValidationError` |
| No GPU on the device | Throws a `SkiaGPUUnavailableError` (see [`Skia.gpu`](https://wcandillon.github.io/react-native-skia/docs/webgpu/index.md#the-gpu-device)) |
| No drawing surface in the browser | Throws a `SkiaSurfaceUnavailableError` |
| The GPU device is lost | Nothing throws: the GPU objects draw nothing and their readbacks reject with an `AbortError`, until they are made again on the new device (see [device loss](https://wcandillon.github.io/react-native-skia/docs/webgpu/index.md#device-loss)) |
| A valid call without a result (a path operation with an empty outcome, the end of an iteration) | Returns `null` |
| Asynchronous work that fails | Rejects with a named error |
| An API the platform does not have | Throws an error named `NotSupportedError` |

## Error classes

Every error React Native Skia raises extends `SkiaError`, which extends `Error`.

| Class | Raised when | Extra field |
| --- | --- | --- |
| `SkiaDecodeError` | Bytes or text cannot be decoded: an image, an SVG, a font, a Lottie file, a picture, an SVG path string. | `format`: what was being decoded. |
| `SkSLCompilationError` | A shader fails to compile. | `messages`: the diagnostics, each with `type`, `message`, `lineNum` and `linePos`, like WebGPU's `GPUCompilationMessage`. |
| `SkiaValidationError` | A call is invalid in a way the types cannot catch: a surface of size zero, pixel data shorter than its image info. | |
| `SkiaOutOfMemoryError` | An allocation fails. | |
| `SkiaGPUUnavailableError` | The device has no GPU Skia can render with. The message is `Skia.gpu.error`. | |
| `SkiaSurfaceUnavailableError` | On the web, the browser will not give a drawing surface: no WebGL context (WebGL disabled or blocked, too many contexts on the page), no graphics context on top of it, or no 2D context to present through. | `context`: `"webgl"`, `"graphics"` or `"2d"`. |
| `SkiaInternalError` | Skia or the graphics driver fails on its own. | |

Three more names follow the `DOMException` names WebGPU uses, as plain `SkiaError`s: `NotSupportedError`, `AbortError` and `NotFoundError`.

## Handling errors

```tsx
import { Skia, SkSLCompilationError } from "react-native-skia";

try {
  const effect = Skia.RuntimeEffect.Make(source);
} catch (e) {
  if (e instanceof SkSLCompilationError) {
    for (const { lineNum, linePos, message } of e.messages) {
      console.log(`${lineNum}:${linePos} ${message}`);
    }
  }
}
```

`instanceof` holds on the React Native runtime (and on the web). A worklet runtime receives errors that keep their `name`, message and extra field, but not their class. In code that may run in a worklet, use `isSkiaError`: it recognizes the errors React Native Skia raised by a marker they carry, so an error of the same name from elsewhere (the `AbortError` of an aborted `fetch`) does not match.

```tsx
import { isSkiaError } from "react-native-skia";

const onError = (e: unknown) => {
  "worklet";
  if (isSkiaError(e, "AbortError")) {
    // The GPU device was lost while the work was pending.
  }
};
```

### Errors on your users' devices

Some failures only happen on some GPUs and drivers, and the ones of the GPU device do not throw: read them with [`Skia.getGPUErrors()`](https://wcandillon.github.io/react-native-skia/docs/webgpu/index.md#errors) and follow [`Skia.gpu.lost`](https://wcandillon.github.io/react-native-skia/docs/webgpu/index.md#device-loss).
To collect them from production by GPU and driver, send them to your monitoring service, or see [Debugging & Monitoring](https://wcandillon.github.io/react-native-skia/docs/getting-started/debugging-and-monitoring/index.md) for a setup with Rétine, the GPU monitoring tool made by the author of React Native Skia.

### An unavailable drawing surface on the web

A browser can refuse a view its drawing surface: WebGL turned off or blocked, or too many WebGL contexts on the page. Catch it with an error boundary and show an empty state. Check the class, not the message, which may change:

```tsx
import { SkiaSurfaceUnavailableError } from "react-native-skia";

const isSurfaceUnavailable = (error: unknown) =>
  error instanceof SkiaSurfaceUnavailableError;
```

# Debugging & Monitoring

Agentic debugging in dev. GPU monitoring in prod.

[Read on the web](https://wcandillon.github.io/react-native-skia/docs/getting-started/debugging-and-monitoring/)

[retine.dev](https://retine.dev) is a GPU monitoring and agentic debugger I created to help me fix bugs in my own GPU user-experiences.
The Rétine SDK is built for React Native WebGPU & Skia. In production, it monitors GPU errors, lost devices, and performance hotspots.
The SDK is currently enabled by default in `apps/example`.

You can read more about it in this [blog post](https://wcandillon.dev/articles/know-your-gpu-fleet).

## Set up

Your coding agent can do the whole setup, from creating the project to checking that the reports arrive. Run this prompt in your app's repository:

> Set up Rétine in this app with the 'React Native Skia setup prompt' of https://wcandillon.github.io/retine.dev/docs/getting-started/index.md

To do it yourself, create a project on [retine.dev](https://retine.dev), then add the SDK to your app. It adds no native code.

```sh
npm install @retine/sdk @retine/react-native
```

Initialize it once, outside of your components, and pass it `Skia`.

```tsx
import { init, useObserveCanvas } from "@retine/react-native";
import { observeSkia } from "@retine/react-native/skia";
import { Canvas, Circle, Skia, useCanvasRef } from "react-native-skia";

const retine = init({
  projectId: "<project id>",
  key: "<write key>",
  app: { name: "my-app", version: "1.0.0" },
  // Debug builds send nothing.
  development: __DEV__,
  // Also send the time to the first frame and the frame statistics.
  performance: true,
});

// Reports the GPU and its driver, and the loss of the GPU device.
observeSkia(retine, Skia);

export const Chart = () => {
  const ref = useCanvasRef();
  // Reports this canvas under a name that is the same on every phone.
  useObserveCanvas(retine, ref, { label: "chart" });
  return (
    <Canvas ref={ref} style={{ flex: 1 }}>
      <Circle cx={128} cy={128} r={64} color="cyan" />
    </Canvas>
  );
};
```

The errors of the GPU device come from [`Skia.getGPUErrors()`](https://wcandillon.github.io/react-native-skia/docs/webgpu/index.md#errors): pass the new ones to `retine.captureError()`, as [the example app does](https://github.com/wcandillon/react-native-skia/blob/main/apps/example/src/monitoring/retine.ts).

The [React Native guide of Rétine](https://wcandillon.github.io/retine.dev/docs/react-native/) covers the rest, including [what is collected](https://wcandillon.github.io/retine.dev/docs/what-is-collected/).

## Examples

Here are two examples of Rétine being useful in our own example app.

In the first one, it reported a crash in the Vulkan driver of an Adreno GPU, that an agent was quickly able to fix.

> Video: From a crash in the Adreno driver to its fix, [#4177](https://github.com/wcandillon/react-native-skia/pull/4177)
>
> The Rétine dashboard shows a crash of the Path Effects example in the Adreno Vulkan driver, in vkCreateFramebuffer. The report is handed to an agent. It finds that Dawn creates the window without a flag that MSAARenderToSingleSampled needs, and stops requesting this feature on Android. The example then draws instead of crashing, and the issue is resolved with a note.

- **Symptom:** the app dies with a `SIGSEGV` in `vkCreateFramebuffer`, in the Vulkan driver of an Adreno GPU, when a canvas draws an antialiased path. We saw it on an Adreno 830, and it was [first reported](https://github.com/wcandillon/react-native-skia/issues/4158) on an Adreno 840.
- **Cause:** Dawn creates the images of the window without a flag that the `MSAARenderToSingleSampled` feature needs. Other drivers tolerate it.
- **Fix:** React Native Skia no longer requests this feature on Android, from version 3.4.2 on.

A crash of the driver ends the app before JavaScript can report it.
The report in the video comes from a build made to reproduce the crash: [the script that tours our examples](https://github.com/wcandillon/react-native-skia/tree/main/apps/example/monitoring) read the signal and the native stack in the system log, and the next launch sent them to Rétine.
In production, pair Rétine with a native crash reporter.

Rétine also measures how smoothly each screen runs on each GPU.
In the second example, it showed that our examples stopped at 60 fps on an iPhone 14 Pro, whose screen runs at 120 Hz, and an agent looked for the reason.

> Video: From 60 to 120 fps on an iPhone 14 Pro, measured before and after the fix
>
> The Performance page of Rétine opens the frame intervals by GPU configuration: half of the examples take 16.7 ms on the Apple A16 of an iPhone 14 Pro. An agent finds that Info.plist lacks the key CADisableMinimumFrameDurationOnPhone, and fixes the Podfile that writes it. Two phones then play the Severance example side by side at half speed, at 60 and at 120 frames per second.

- **Symptom:** frames are 16.7 ms apart on an iPhone with a ProMotion display, where 8.3 ms is expected.
- **Cause:** the `Info.plist` of the app lacks `CADisableMinimumFrameDurationOnPhone`, so iOS caps the app at 60 Hz.
- **Fix:** set the key to `true` and build the app again. In our example app, this took the same animation from 59.9 to 119.9 fps.

See [High refresh rate displays](https://wcandillon.github.io/react-native-skia/docs/canvas/overview/index.md#high-refresh-rate-displays) for the apps that need it.

import React from "react";

import { itRunsE2eOnly } from "../../../__tests__/setup";
import { AlphaType, BlendMode, ColorType } from "../../../skia/types";
import { Fill, Image as SkiaImage } from "../../components";
import {
  DEVICE_TAKES_MILLISECONDS,
  images,
  nameColor,
  readAllPixels,
  readScreenColor,
  surface,
  wait,
} from "../setup";

// The share of pixels that are not white.
const paintedShare = (pixels: Float32Array | Uint8Array) => {
  let painted = 0;
  for (let i = 0; i < pixels.length; i += 4) {
    if (pixels[i] < 240 || pixels[i + 1] < 240 || pixels[i + 2] < 240) {
      painted++;
    }
  }
  return painted / (pixels.length / 4);
};

// The share of pixels that differ between two snapshots of the same size by
// more than a few units in a channel.
const differingShare = (
  a: Float32Array | Uint8Array,
  b: Float32Array | Uint8Array
) => {
  let differing = 0;
  for (let i = 0; i < a.length; i += 4) {
    if (
      Math.abs(a[i] - b[i]) > 8 ||
      Math.abs(a[i + 1] - b[i + 1]) > 8 ||
      Math.abs(a[i + 2] - b[i + 2]) > 8
    ) {
      differing++;
    }
  }
  return differing / (a.length / 4);
};

// WebGPU's GPUBufferMapState.
type GpuBufferMapState = "unmapped" | "pending" | "mapped";

// The harness's own canvas holds a window on the device: unmounted while
// `run` runs, and mounted again after it, for the cases and specs that follow.
const withoutHarnessCanvas = async (run: () => Promise<void>) => {
  await surface.eval(
    (_Skia, ctx) => {
      ctx.hideCanvas();
      return null;
    },
    {} as { readonly hideCanvas: () => void }
  );
  try {
    await run();
  } finally {
    await surface.eval(
      (_Skia, ctx) => {
        ctx.showCanvas();
        return null;
      },
      {} as { readonly showCanvas: () => void }
    );
  }
};

// Loses the device, once it has lived long enough to be replaced at once,
// after mapping a buffer on it, and reads the buffer once Skia.gpu.lost
// resolves: Dawn unmaps the buffers of a device it destroys, and a loss alone
// leaves them mapped.
const loseDeviceWithMappedBuffer = async () => {
  await wait(DEVICE_TAKES_MILLISECONDS);
  return surface.eval(
    (Skia, ctx) => {
      // No async/await: the code runs through Hermes' eval on the device.
      ctx.mapGpuBuffer();
      const { lost } = Skia.gpu;
      ctx.forceGpuDeviceLoss();
      return lost.then(() => ctx.mappedGpuBufferState());
    },
    {} as {
      readonly mapGpuBuffer: () => void;
      readonly forceGpuDeviceLoss: () => void;
      readonly mappedGpuBufferState: () => GpuBufferMapState | null;
    }
  );
};

// Skia.gpu describes the GPU probed the first time the GPU is asked for. The
// test devices have one; a device without one keeps the app running with blank
// canvases, which this suite cannot exercise.
describe("GPU info", () => {
  itRunsE2eOnly("reports the GPU Skia renders with", async () => {
    const gpu = await surface.eval((Skia) => {
      const { lost, ...rest } = Skia.gpu;
      return { ...rest, lostIsPromise: lost instanceof Promise };
    });
    expect(gpu.isAvailable).toBe(true);
    expect(gpu.error).toBeNull();
    expect(gpu.backend).toBe(surface.OS === "android" ? "Vulkan" : "Metal");
    expect(typeof gpu.device).toBe("string");
    expect(typeof gpu.description).toBe("string");
    // Metal adapters meet the WebGPU core requirements; an Android device
    // without a core Vulkan adapter renders at the compatibility level.
    if (surface.OS === "ios") {
      expect(gpu.featureLevel).toBe("core");
    } else {
      expect(["core", "compatibility"]).toContain(gpu.featureLevel);
    }
    expect(gpu.lostIsPromise).toBe(true);
    // The test app is in front while the suite runs.
    expect(gpu.foreground).toBe(true);
  });

  // The device harness forces the loss through react-native-webgpu's
  // forceLossForTesting on the device Skia shares (see Tests.tsx). Skia then
  // replaces the device: Skia.gpu.lost resolves, GPU work made afterwards
  // runs on the new device, and what was made before draws nothing but does
  // not crash.
  itRunsE2eOnly("replaces a lost GPU device", async () => {
    // No async/await: the code runs through Hermes' eval on the device.
    const result = await surface.eval(
      (Skia, ctx) => {
        const before = Skia.gpu;
        // Made on the device about to be lost: dead afterwards, but safe.
        const stale = Skia.Surface.MakeOffscreen(16, 16);
        stale.getCanvas().drawColor(Skia.Color("red"));
        stale.flush();
        const { lost } = before;
        const sameLostPromise = Skia.gpu.lost === lost;
        ctx.forceGpuDeviceLoss();
        // Like a WebGPU device's factories, the GPU factories do not throw
        // around a loss: what they make while the device is lost draws
        // nothing, and its readbacks reject with an AbortError.
        let threwAroundLoss: string | null = null;
        let duringLoss: ReturnType<typeof Skia.Surface.MakeOffscreen> | null =
          null;
        try {
          duringLoss = Skia.Surface.MakeOffscreen(16, 16);
          duringLoss.getCanvas().drawColor(Skia.Color("red"));
          duringLoss.flush();
        } catch (e) {
          threwAroundLoss = (e as Error).name;
        }
        const settled = (promise: Promise<unknown>) =>
          promise.then(
            () => "resolved",
            (e: Error) => e.name
          );
        return lost.then((info) => {
          const after = Skia.gpu;
          // Using what the lost device made: no crash, nothing drawn.
          stale.getCanvas().drawColor(Skia.Color("cyan"));
          stale.flush();
          const staleSnapshot = stale.makeImageSnapshot();
          const duringLossSnapshot = duringLoss
            ? duringLoss.makeImageSnapshot()
            : null;
          const staleTexture = stale.asImage();
          // Awaiting them says so: the draws are lost.
          stale.getCanvas().drawColor(Skia.Color("cyan"));
          const staleFlush = stale.flushAsync().then(
            () => null,
            (e: Error) => e.message
          );
          // The new device renders.
          const fresh = Skia.Surface.MakeOffscreen(16, 16);
          fresh.getCanvas().drawColor(Skia.Color("cyan"));
          let staleUpload = "returned";
          try {
            staleSnapshot.makeTextureImage();
          } catch (e) {
            staleUpload = (e as Error).name;
          }
          return Promise.all([
            fresh.flushAsync().then(() => staleFlush),
            Promise.all([
              settled(staleSnapshot.readPixels()),
              settled(
                stale.getCanvas().readPixels(0, 0, {
                  width: 1,
                  height: 1,
                  colorType: ctx.colorType,
                  alphaType: ctx.alphaType,
                })
              ),
              settled(staleSnapshot.encodeToBytes()),
              settled(staleSnapshot.makeRasterImage()),
            ]),
            duringLossSnapshot
              ? settled(duringLossSnapshot.readPixels())
              : "resolved",
            fresh.makeImageSnapshot().readPixels(8, 8, {
              width: 1,
              height: 1,
              colorType: ctx.colorType,
              alphaType: ctx.alphaType,
            }),
          ]).then(([staleFlushError, staleReads, duringLossRead, pixel]) => ({
            staleFlushError,
            sameLostPromise,
            reason: info.reason,
            message: info.message,
            wasAvailable: before.isAvailable,
            isAvailable: after.isAvailable,
            error: after.error,
            newLostPromise: after.lost !== lost,
            staleReads: [...staleReads, staleUpload],
            staleSizes: [
              staleSnapshot.width(),
              staleSnapshot.height(),
              staleTexture.width(),
              staleTexture.height(),
            ],
            duringLossRead,
            threwAroundLoss,
            pixel: Array.from(pixel),
          }));
        });
      },
      {
        colorType: ColorType.RGBA_8888,
        alphaType: AlphaType.Unpremul,
      } as {
        colorType: ColorType;
        alphaType: AlphaType;
        forceGpuDeviceLoss: () => void;
      }
    );
    expect(result.sameLostPromise).toBe(true);
    expect(result.wasAvailable).toBe(true);
    expect(result.reason).toBe("unknown");
    expect(result.message).toContain("forceLossForTesting");
    expect(result.isAvailable).toBe(true);
    expect(result.error).toBeNull();
    expect(result.newLostPromise).toBe(true);
    // Awaiting the draws of the lost device says so: they are lost.
    expect(result.staleFlushError).toContain("the GPU device was lost");
    // Nothing can be read back from what the lost device made, its images
    // keep its size, and a dead image is uploaded as it is.
    expect(result.staleReads).toEqual([
      "AbortError",
      "AbortError",
      "AbortError",
      "AbortError",
      "returned",
    ]);
    expect(result.staleSizes).toEqual([16, 16, 16, 16]);
    expect(result.threwAroundLoss).toBeNull();
    // Made before the loss was reported, or dead: either way, no throw.
    expect(["resolved", "AbortError"]).toContain(result.duringLossRead);
    expect(nameColor(Uint8Array.from(result.pixel))).toBe("cyan");
    // Views render on the new device too: the canvas records its content
    // again, and its window is configured on the device.
    const image = await surface.draw(<Fill color="cyan" />);
    expect(await readScreenColor(image, 1 / 2)).toBe("cyan");
  });

  // The texture of a CPU image drawn before the loss was uploaded on the lost
  // device: the shared image cache lets it go, and the canvas drawing the
  // image after the replacement uploads it again, on the new device.
  itRunsE2eOnly("uploads the CPU images again on the new device", async () => {
    const { width, height } = surface;
    const drawLogo = () =>
      surface.draw(
        <>
          <Fill color="white" />
          <SkiaImage
            image={images.skiaLogoPng}
            x={0}
            y={0}
            width={width}
            height={height}
            fit="fill"
          />
        </>
      );
    const before = await readAllPixels(await drawLogo());
    expect(paintedShare(before)).toBeGreaterThan(0.1);
    const replaced = await surface.eval(
      (Skia, ctx) => {
        // No async/await: the code runs through Hermes' eval on the device.
        const { lost } = Skia.gpu;
        ctx.forceGpuDeviceLoss();
        return lost.then(() => Skia.gpu.isAvailable);
      },
      {} as { forceGpuDeviceLoss: () => void }
    );
    expect(replaced).toBe(true);
    const after = await readAllPixels(await drawLogo());
    expect(paintedShare(after)).toBeGreaterThan(0.1);
    expect(after.length).toBe(before.length);
    expect(differingShare(before, after)).toBeLessThan(0.001);
  });

  // No window holds a surface on the lost device, and none presents on it
  // again: the replacement destroys it.
  itRunsE2eOnly("destroys a lost device as it is replaced", () =>
    withoutHarnessCanvas(async () => {
      await surface.screen("Empty");
      expect(await loseDeviceWithMappedBuffer()).toBe("unmapped");
    })
  );

  // The canvas holds a surface on the lost device: the replacement lets go
  // of it before it destroys the device, and the canvas's next frame makes
  // one on the new device. A screen shown again keeps its instance, so the
  // canvas mounts after Empty, on the device about to be lost.
  itRunsE2eOnly(
    "draws on the new device in a window the lost device held",
    () =>
      withoutHarnessCanvas(async () => {
        await surface.screen("Empty");
        expect(
          await readScreenColor(await surface.screen("GpuReplacement"), 1 / 2)
        ).toBe("cyan");
        expect(await loseDeviceWithMappedBuffer()).toBe("unmapped");
        expect(
          await readScreenColor(await surface.screen("GpuReplacement"), 1 / 2)
        ).toBe("red");
      })
  );

  // JS keeps drawing on an offscreen surface made before the loss while the
  // replacement destroys the device, with a blend mode that reads what the
  // surface holds, which flushes at each draw on a GPU that cannot read its
  // target as it draws: the surface draws nothing once its device is
  // destroyed, and one made on the new device draws.
  itRunsE2eOnly(
    "keeps drawing on a surface of the device the replacement destroys",
    () =>
      withoutHarnessCanvas(async () => {
        await surface.screen("Empty");
        await wait(DEVICE_TAKES_MILLISECONDS);
        const result = await surface.eval(
          (Skia, ctx) => {
            // No async/await: the code runs through Hermes' eval on the device.
            const paint = Skia.Paint();
            paint.setBlendMode(ctx.multiply);
            const kept = Skia.Surface.MakeOffscreen(256, 256)!;
            let draws = 0;
            const draw = () => {
              const canvas = kept.getCanvas();
              for (let index = 0; index < 50; index++) {
                paint.setColor(Skia.Color(`rgba(${index * 5}, 80, 160, 0.5)`));
                canvas.drawCircle(
                  (index * 7) % 256,
                  (index * 13) % 256,
                  24,
                  paint
                );
              }
              kept.makeImageSnapshot();
              draws++;
            };
            const timer = setInterval(draw, 2);
            const { lost } = Skia.gpu;
            return new Promise((resolve) => setTimeout(resolve, 300))
              .then(() => {
                ctx.forceGpuDeviceLoss();
                return lost;
              })
              .then(() => new Promise((resolve) => setTimeout(resolve, 1000)))
              .then(() => {
                clearInterval(timer);
                kept.dispose();
                // The new device renders.
                const fresh = Skia.Surface.MakeOffscreen(4, 4)!;
                fresh.getCanvas().drawColor(Skia.Color("cyan"));
                return fresh.flushAsync().then(() =>
                  fresh.makeImageSnapshot().readPixels(1, 1, {
                    width: 1,
                    height: 1,
                    colorType: ctx.colorType,
                    alphaType: ctx.alphaType,
                  })
                );
              })
              .then((pixel) => ({
                draws,
                pixel: pixel === null ? null : Array.from(pixel),
              }));
          },
          {
            multiply: BlendMode.Multiply,
            colorType: ColorType.RGBA_8888,
            alphaType: AlphaType.Unpremul,
          } as {
            readonly multiply: BlendMode;
            readonly colorType: ColorType;
            readonly alphaType: AlphaType;
            readonly forceGpuDeviceLoss: () => void;
          }
        );
        expect(result.draws).toBeGreaterThan(0);
        expect(nameColor(result.pixel && Uint8Array.from(result.pixel))).toBe(
          "cyan"
        );
      })
  );
});

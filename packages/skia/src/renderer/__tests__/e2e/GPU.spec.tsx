import React from "react";

import { itRunsE2eOnly, itRunsNodeOnly } from "../../../__tests__/setup";
import { AlphaType, ColorType } from "../../../skia/types";
import { Fill, Image as SkiaImage } from "../../components";
import {
  images,
  nameColor,
  readAllPixels,
  readScreenColor,
  surface,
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

// The slice of react-native-webgpu the suite uses. The
// example app installs it, and its RNWebGPU global is available to code
// evaluated on the device. The package does not depend on @webgpu/types.
declare const RNWebGPU: {
  importDevice: (pointer: bigint) => {
    adapterInfo: { device: string; isFallbackAdapter: boolean };
    features: ReadonlySet<string>;
    limits: { maxTextureDimension2D: number; maxColorAttachments: number };
    createSampler(descriptor: { maxAnisotropy: number }): unknown;
  };
};

// Skia.gpu describes the GPU probed the first time the GPU is asked for. The
// test devices have one; a device without one keeps the app running with blank
// canvases, which this suite cannot exercise.
describe("GPU info", () => {
  itRunsNodeOnly("has no Dawn capabilities on CanvasKit", async () => {
    expect(await surface.eval((Skia) => Skia.getGPUCapabilities())).toBeNull();
  });

  itRunsE2eOnly("reports the selected adapter and shared device", async () => {
    const result = await surface.eval((Skia) => {
      const snapshot = Skia.getGPUCapabilities()!;
      const json = JSON.stringify(snapshot);
      // A caller editing its copy must not change the next snapshot.
      snapshot.adapter.features.length = 0;
      snapshot.device.limits.maxTextureDimension2D = 0;
      const fresh = Skia.getGPUCapabilities()!;
      const shared = RNWebGPU.importDevice(Skia.getNativeDevice());
      const { backend, vendor, architecture, description, featureLevel } =
        Skia.gpu;
      return {
        fresh,
        unchanged: JSON.stringify(fresh) === json,
        identity: {
          backend,
          vendor,
          architecture,
          description,
          device: shared.adapterInfo.device,
          isFallbackAdapter: shared.adapterInfo.isFallbackAdapter,
        },
        featureLevel,
        enabled: Array.from(shared.features).sort(),
        maxTextureDimension2D: shared.limits.maxTextureDimension2D,
        maxColorAttachments: shared.limits.maxColorAttachments,
      };
    });
    const { adapter, device } = result.fresh;
    expect(result.unchanged).toBe(true);
    expect(adapter).toMatchObject(result.identity);
    expect(["discrete GPU", "integrated GPU", "CPU", "unknown"]).toContain(
      adapter.type
    );
    for (const n of [
      adapter.vendorID,
      adapter.deviceID,
      adapter.subgroupMinSize,
      adapter.subgroupMaxSize,
    ]) {
      expect(Number.isInteger(n)).toBe(true);
    }
    if (surface.OS === "ios") {
      expect(adapter.vkDriverVersion).toBeNull();
    } else if (adapter.features.includes("adapter-properties-vk")) {
      expect(Number.isInteger(adapter.vkDriverVersion)).toBe(true);
    }
    for (const heap of adapter.memoryHeaps) {
      expect(heap.size).toBeGreaterThan(0);
      expect(Number.isInteger(heap.properties)).toBe(true);
    }
    for (const { features, limits } of [adapter, device]) {
      expect(features.length).toBeGreaterThan(0);
      expect(features).toEqual([...new Set(features)].sort());
      expect(limits.maxBufferSize).toBeGreaterThan(0);
      expect(limits.maxStorageBuffersInVertexStage).toBeGreaterThanOrEqual(0);
    }
    expect(adapter.limits.maxTextureDimension2D).toBeGreaterThanOrEqual(
      device.limits.maxTextureDimension2D
    );
    expect(device.featureLevel).toBe(result.featureLevel);
    expect(device.features).toEqual(result.enabled);
    expect(device.limits.maxTextureDimension2D).toBe(
      result.maxTextureDimension2D
    );
    expect(device.limits.maxColorAttachments).toBe(result.maxColorAttachments);
  });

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
    // True on an emulator that renders on the CPU, which CI's may be.
    expect(typeof gpu.isFallbackAdapter).toBe("boolean");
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
        ctx.forceGPUDeviceLoss();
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
          const capabilities = Skia.getGPUCapabilities();
          // Using what the lost device made: no crash, nothing drawn.
          stale.getCanvas().drawColor(Skia.Color("cyan"));
          stale.flush();
          const staleSnapshot = stale.makeImageSnapshot();
          const duringLossSnapshot = duringLoss
            ? duringLoss.makeImageSnapshot()
            : null;
          // Awaiting them says so: the draws are lost.
          stale.getCanvas().drawColor(Skia.Color("cyan"));
          const staleFlush = stale.flushAsync().then(
            () => null,
            (e: Error) => e.message
          );
          // The new device renders.
          const fresh = Skia.Surface.MakeOffscreen(16, 16);
          fresh.getCanvas().drawColor(Skia.Color("cyan"));
          return Promise.all([
            fresh.flushAsync().then(() => staleFlush),
            settled(staleSnapshot.readPixels()),
            duringLossSnapshot
              ? settled(duringLossSnapshot.readPixels())
              : "resolved",
            fresh.makeImageSnapshot().readPixels(8, 8, {
              width: 1,
              height: 1,
              colorType: ctx.colorType,
              alphaType: ctx.alphaType,
            }),
          ]).then(([staleFlushError, staleRead, duringLossRead, pixel]) => ({
            staleFlushError,
            sameLostPromise,
            reason: info.reason,
            message: info.message,
            wasAvailable: before.isAvailable,
            isAvailable: after.isAvailable,
            capabilitiesAvailable:
              capabilities?.device.featureLevel === after.featureLevel,
            error: after.error,
            newLostPromise: after.lost !== lost,
            staleRead,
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
        forceGPUDeviceLoss: () => void;
      }
    );
    expect(result.sameLostPromise).toBe(true);
    expect(result.wasAvailable).toBe(true);
    expect(result.reason).toBe("unknown");
    expect(result.message).toContain("forceLossForTesting");
    expect(result.isAvailable).toBe(true);
    expect(result.capabilitiesAvailable).toBe(true);
    expect(result.error).toBeNull();
    expect(result.newLostPromise).toBe(true);
    // Awaiting the draws of the lost device says so: they are lost.
    expect(result.staleFlushError).toContain("the GPU device was lost");
    // Nothing can be read back from what the lost device made.
    expect(result.staleRead).toBe("AbortError");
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
        ctx.forceGPUDeviceLoss();
        return lost.then(() => Skia.gpu.isAvailable);
      },
      {} as { forceGPUDeviceLoss: () => void }
    );
    expect(replaced).toBe(true);
    const after = await readAllPixels(await drawLogo());
    expect(paintedShare(after)).toBeGreaterThan(0.1);
    expect(after.length).toBe(before.length);
    expect(differingShare(before, after)).toBeLessThan(0.001);
  });
});

// Skia.getGPUErrors() lists what the GPU device reports outside of an error
// scope. The error is made through react-native-webgpu, on the device Skia
// shares with it: a sampler that is not valid, twice. The device tells Skia
// alone, which is the point: the imported GPUDevice hears nothing of it. The
// test apps are debug builds, whose device validates sampler descriptors.
describe("GPU errors", () => {
  itRunsE2eOnly("lists the errors of the GPU device", async () => {
    const result = await surface.eval((Skia) => {
      // Uses the GPU, so that the device exists.
      const offscreen = Skia.Surface.MakeOffscreen(16, 16)!;
      offscreen.getCanvas().drawColor(Skia.Color("cyan"));
      offscreen.flush();
      offscreen.dispose();
      const before = Skia.getGPUErrors();
      const last = before[before.length - 1];
      const start = Date.now();
      const device = RNWebGPU.importDevice(Skia.getNativeDevice());
      device.createSampler({ maxAnisotropy: 0 });
      device.createSampler({ maxAnisotropy: 0 });
      // Dawn reports before the call returns or right after it: read a
      // little later.
      return new Promise<void>((resolve) => setTimeout(resolve, 200)).then(
        () => {
          const errors = Skia.getGPUErrors();
          // Running this test again in the same app can increment the last
          // entry without creating a new one.
          const added = errors
            .filter(({ id }) => !last || id >= last.id)
            .map((error) => ({
              ...error,
              count: error.count - (error.id === last?.id ? last.count : 0),
            }))
            .filter(({ count }) => count > 0);
          return {
            added: added.map(({ type, count }) => ({ type, count })),
            hasMessage: added.every((error) => error.message.length > 0),
            timed: added.every(
              (error) =>
                error.timestamp >= start - 1000 &&
                error.timestamp <= Date.now() + 1000
            ),
            oldestFirst: errors.every(
              (error, i) => i === 0 || error.id === errors[i - 1].id + 1
            ),
            bounded: errors.length <= 32,
            newArrayOnEachRead: Skia.getGPUErrors() !== errors,
            // An error is not a loss: the device still renders.
            isAvailable: Skia.gpu.isAvailable,
          };
        }
      );
    });
    // The same error twice in a row is one entry, counted twice.
    expect(result.added).toEqual([{ type: "validation", count: 2 }]);
    expect(result.hasMessage).toBe(true);
    expect(result.timed).toBe(true);
    expect(result.oldestFirst).toBe(true);
    expect(result.bounded).toBe(true);
    expect(result.newArrayOnEachRead).toBe(true);
    expect(result.isAvailable).toBe(true);
  });
});

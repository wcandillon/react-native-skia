import { itRunsE2eOnly } from "../../../__tests__/setup";
import { AlphaType, ColorType } from "../../../skia/types";
import { surface } from "../setup";

// What a promise for GPU work in flight does to the rest of the app. A
// surface is given enough translucent layers of a slow shader to keep the GPU
// busy for a while (at least `minBusyMs`, found by doubling the layers), a
// promise is asked for that work, and another surface is flushed meanwhile.
type Pending = "flushAsync" | "readPixels";

interface Result {
  // How long the GPU took for the busy surface, from its flush.
  busyMs: number;
  // How long the flush() of the other surface took meanwhile.
  flushMs: number;
}

const flushWhilePending = async (pending: Pending) => {
  const result = await surface.eval(
    (Skia, ctx) => {
      const now = () => performance.now();
      const size = 1024;
      const busy = Skia.Surface.MakeOffscreen(size, size)!;
      const other = Skia.Surface.MakeOffscreen(8, 8)!;
      const effect = Skia.RuntimeEffect.Make(`
half4 main(float2 xy) {
  float x = fract(xy.x * 0.013 + xy.y * 0.017);
  for (int i = 0; i < 64; i++) {
    x = fract(sin(x * 12.9898 + 78.233) * 43758.5453);
  }
  return half4(x * 0.5, 0.0, 0.0, 0.5);
}`)!;
      const paint = Skia.Paint();
      paint.setShader(effect.makeShader([]));
      const rect = Skia.XYWHRect(0, 0, size, size);
      // Translucent, so that no layer hides another and each one is shaded.
      const draw = (layers: number) => {
        const canvas = busy.getCanvas();
        for (let i = 0; i < layers; i++) {
          canvas.drawRect(rect, paint);
        }
      };
      const calibrate = (layers: number): Promise<number> => {
        draw(layers);
        const start = now();
        return busy.flushAsync().then(() => {
          if (now() - start >= ctx.minBusyMs || layers >= 4096) {
            return layers;
          }
          return calibrate(layers * 2);
        });
      };
      // A first flush compiles the shader, which must not count as GPU time.
      draw(1);
      const warmedUp = busy.flushAsync();
      return warmedUp
        .then(() => calibrate(1))
        .then((layers) => {
          draw(layers);
          const start = now();
          let busyMs = -1;
          let settled: Promise<void>;
          if (ctx.pending === "flushAsync") {
            settled = busy.flushAsync().then(() => {
              busyMs = now() - start;
            });
          } else {
            busy.flush();
            settled = busy
              .makeImageSnapshot()
              .readPixels(0, 0, {
                width: 1,
                height: 1,
                colorType: ctx.colorType,
                alphaType: ctx.alphaType,
              })
              .then(() => {
                busyMs = now() - start;
              });
          }
          // Gives whatever watches the promise the time to start watching.
          const spin = now();
          while (now() - spin < 2) {
            // The JS thread must not yield here.
          }
          other.getCanvas().drawColor(Skia.Color("red"));
          const before = now();
          other.flush();
          const flushMs = now() - before;
          return settled.then(() => ({ busyMs, flushMs }));
        });
    },
    {
      pending,
      minBusyMs: 80,
      colorType: ColorType.RGBA_8888,
      alphaType: AlphaType.Unpremul,
    }
  );
  return result as unknown as Result;
};

describe("Pending GPU work", () => {
  itRunsE2eOnly(
    "a pending flushAsync() does not hold up the flush of another surface",
    async () => {
      const { busyMs, flushMs } = await flushWhilePending("flushAsync");
      expect(busyMs).toBeGreaterThan(20);
      // A flush that waits for the GPU takes about as long as the busy one.
      expect(flushMs).toBeLessThan(busyMs / 4);
    }
  );

  itRunsE2eOnly(
    "a pending readPixels() does not hold up the flush of another surface",
    async () => {
      const { busyMs, flushMs } = await flushWhilePending("readPixels");
      expect(busyMs).toBeGreaterThan(20);
      expect(flushMs).toBeLessThan(busyMs / 4);
    }
  );
});

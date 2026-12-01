import { itRunsE2eOnly } from "../../../__tests__/setup";
import { AlphaType, ColorType } from "../../../skia/types";
import { surface } from "../setup";

const MB = 1024 * 1024;

// Every check puts the defaults back, whatever happens: the app runs the
// other suites with them.
describe("GPU budgets", () => {
  itRunsE2eOnly("reports the default budgets", async () => {
    const result = await surface.eval((Skia) => {
      // Uses the GPU, so that the context exists.
      const offscreen = Skia.Surface.MakeOffscreen(16, 16)!;
      offscreen.getCanvas().drawColor(Skia.Color("cyan"));
      offscreen.flush();
      const memory = Skia.getGpuMemory();
      offscreen.dispose();
      return {
        context: memory.context.budget,
        imageCache: memory.imageCache.budget,
        // A live surface has a drawing recorder.
        recorders: memory.recorders.budget > 0,
        valid: [memory.context, memory.recorders, memory.imageCache].every(
          ({ bytes, budget }) =>
            Number.isFinite(bytes) &&
            bytes >= 0 &&
            Number.isFinite(budget) &&
            budget >= 0
        ),
      };
    });
    expect(result).toEqual({
      context: 256 * MB,
      imageCache: 128 * MB,
      recorders: true,
      valid: true,
    });
  });

  itRunsE2eOnly("sets the context and image cache budgets", async () => {
    const result = await surface.eval(
      (Skia, ctx) => {
        try {
          Skia.setGpuBudgets({ context: 64 * ctx.MB, imageCache: 32 * ctx.MB });
          const set = Skia.getGpuMemory();
          // A budget left out stays as it is.
          Skia.setGpuBudgets({});
          const kept = Skia.getGpuMemory();
          return [
            set.context.budget,
            set.imageCache.budget,
            kept.context.budget,
            kept.imageCache.budget,
          ];
        } finally {
          Skia.setGpuBudgets({
            context: 256 * ctx.MB,
            imageCache: 128 * ctx.MB,
          });
        }
      },
      { MB }
    );
    expect(result).toEqual([64 * MB, 32 * MB, 64 * MB, 32 * MB]);
  });

  itRunsE2eOnly(
    "releases the image cache down to a lowered budget",
    async () => {
      const result = await surface.eval(
        (Skia, ctx) => {
          try {
            // A CPU image: drawing it on the GPU uploads it to the cache.
            const size = 256;
            const pixels = new Uint8Array(size * size * 4).fill(255);
            const image = Skia.Image.MakeRaster(
              {
                width: size,
                height: size,
                colorType: ctx.colorType,
                alphaType: ctx.alphaType,
              },
              Skia.Data.fromBytes(pixels),
              size * 4
            )!;
            const offscreen = Skia.Surface.MakeOffscreen(size, size)!;
            offscreen.getCanvas().drawImage(image, 0, 0);
            offscreen.flush();
            const before = Skia.getGpuMemory().imageCache.bytes;
            Skia.setGpuBudgets({ imageCache: 0 });
            const after = Skia.getGpuMemory().imageCache.bytes;
            offscreen.dispose();
            return { uploaded: before >= size * size * 4, after };
          } finally {
            Skia.setGpuBudgets({ imageCache: 128 * ctx.MB });
          }
        },
        {
          MB,
          colorType: ColorType.RGBA_8888,
          alphaType: AlphaType.Unpremul,
        }
      );
      expect(result).toEqual({ uploaded: true, after: 0 });
    }
  );

  itRunsE2eOnly("draws as before with a recorder budget of 0", async () => {
    const result = await surface.eval(
      (Skia, ctx) => {
        const info = {
          width: 16,
          height: 16,
          colorType: ctx.colorType,
          alphaType: ctx.alphaType,
        };
        try {
          Skia.setGpuBudgets({ recorder: 0 });
          const paint = Skia.Paint();
          paint.setColor(Skia.Color("red"));
          paint.setMaskFilter(Skia.MaskFilter.MakeBlur(0, 8, true));
          for (let i = 0; i < 5; i++) {
            const scratch = Skia.Surface.MakeOffscreen(256, 256)!;
            scratch.getCanvas().drawCircle(128, 128, 64, paint);
            scratch.flush();
            scratch.dispose();
          }
          const target = Skia.Surface.MakeOffscreen(16, 16)!;
          target.getCanvas().drawColor(Skia.Color("lime"));
          target.flush();
          // Made with a budget of 0, as the scratch surfaces were.
          const memory = Skia.getGpuMemory().recorders;
          return target
            .getCanvas()
            .readPixels(0, 0, info)
            .then((pixels) => ({
              pixel: pixels ? Array.from(pixels.slice(0, 4)) : null,
              valid: memory.bytes >= 0 && memory.budget >= 0,
            }));
        } finally {
          Skia.setGpuBudgets({ recorder: 256 * ctx.MB });
        }
      },
      { MB, colorType: ColorType.RGBA_8888, alphaType: AlphaType.Unpremul }
    );
    expect(result).toEqual({ pixel: [0, 255, 0, 255], valid: true });
  });

  itRunsE2eOnly("rejects a budget that is not a size", async () => {
    const result = await surface.eval((Skia) => {
      const attempt = (budgets: unknown) => {
        try {
          Skia.setGpuBudgets(budgets as never);
          return "none";
        } catch (e) {
          return (e as Error).name;
        }
      };
      const errors = [
        attempt(undefined),
        attempt({ recorder: "big" }),
        attempt({ context: -1 }),
        attempt({ imageCache: NaN }),
        // Nothing is applied when one of them is wrong.
        attempt({ context: 1, imageCache: -1 }),
      ];
      return { errors, context: Skia.getGpuMemory().context.budget };
    });
    expect(result).toEqual({
      errors: [
        "TypeError",
        "TypeError",
        "RangeError",
        "RangeError",
        "RangeError",
      ],
      context: 256 * MB,
    });
  });
});

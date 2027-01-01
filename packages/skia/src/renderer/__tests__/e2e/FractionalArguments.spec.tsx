import { resolveFile, surface } from "../setup";

const RobotoMedium = Array.from(
  resolveFile("skia/__tests__/assets/Roboto-Medium.ttf")
);

// Skia takes and returns floats for all of these: none may be rounded on the
// way to or from JS.
describe("Fractional arguments", () => {
  it("should keep a fractional stroke miter", async () => {
    const result = await surface.eval((Skia) => {
      const paint = Skia.Paint();
      paint.setStrokeMiter(1.5);
      return paint.getStrokeMiter();
    });
    expect(result).toBe(1.5);
  });

  it("should return fractional glyph intercepts", async () => {
    const result = await surface.eval(
      (Skia, ctx) => {
        const typeface = Skia.Typeface.MakeFromData(
          Skia.Data.fromBytes(new Uint8Array(ctx.RobotoMedium))
        )!;
        const font = Skia.Font(typeface, 32);
        const ids = font.getGlyphIDs("O");
        return font.getGlyphIntercepts(ids, [Skia.Point(0, 0)], -12, -10);
      },
      { RobotoMedium }
    );
    expect(result.length).toBeGreaterThan(0);
    expect(result.some((x) => !Number.isInteger(x))).toBe(true);
  });

  it("should accept a discrete path effect with segments under a pixel", async () => {
    const result = await surface.eval(
      (Skia) => Skia.PathEffect.MakeDiscrete(0.5, 0.25, 0) !== null
    );
    expect(result).toBe(true);
  });

  it("should offset dashes by a fraction of a pixel", async () => {
    const result = await surface.eval((Skia) => {
      const coverage = (phase: number) => {
        const recorder = Skia.Surface.MakeRaster(16, 4);
        const paint = Skia.Paint();
        paint.setStyle(1);
        paint.setStrokeWidth(4);
        paint.setPathEffect(Skia.PathEffect.MakeDash([4, 4], phase));
        recorder.getCanvas().drawLine(0, 2, 16, 2, paint);
        recorder.flush();
        return recorder.makeImageSnapshot().readPixels(0, 0, {
          width: 16,
          height: 1,
          colorType: 4,
          alphaType: 3,
        });
      };
      return Promise.all([coverage(0), coverage(0.5)]).then(
        ([none, half]) => Array.from(none!).join() !== Array.from(half!).join()
      );
    });
    expect(result).toBe(true);
  });
});

import { setupSkia } from "../../__tests__/setup";

// skia-wasm end to end: the web API draws on Dawn.
describe("skia-wasm", () => {
  it("draws a circle", async () => {
    const { surface, canvas, Skia, center } = setupSkia();
    const paint = Skia.Paint();
    paint.setColor(Skia.Color("cyan"));
    canvas.drawCircle(center.x, center.y, 64, paint);
    surface.flush();
    const image = surface.makeImageSnapshot();
    const pixels = (await image.readPixels(128, 128, {
      width: 1,
      height: 1,
      colorType: 4,
      alphaType: 3,
    }))!;
    expect(Array.from(pixels)).toEqual([0, 255, 255, 255]);
  });
});

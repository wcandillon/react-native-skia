import { itSkipsWasm } from "../../../__tests__/setup";
import { BirdGIF, resolveFile, surface } from "../setup";

// The bytes of an image as an array, for surface.eval().
const bytesOf = (uri: string) => Array.from(resolveFile(uri));

describe("Async decoding", () => {
  it("decodes an image off the JS thread", async () => {
    const size = await surface.eval(
      async (Skia, { data }) => {
        const image = await Skia.Image.MakeFromEncodedAsync(
          Skia.Data.fromBytes(new Uint8Array(data))
        );
        return [image.width(), image.height()];
      },
      { data: bytesOf("skia/__tests__/assets/oslo-mini.jpg") }
    );
    expect(size).toEqual([256, 158]);
  });

  it("rejects bytes that are not an image with a SkiaDecodeError", async () => {
    const error = await surface.eval(async (Skia) => {
      try {
        await Skia.Image.MakeFromEncodedAsync(
          Skia.Data.fromBytes(new Uint8Array([1, 2, 3, 4]))
        );
        return null;
      } catch (e) {
        const { name, message, format } = e as Error & { format?: string };
        return { name, message, format };
      }
    });
    expect(error).toEqual({
      name: "SkiaDecodeError",
      message: "Could not decode the image",
      format: "image",
    });
  });

  // skia-wasm decodes animated images with the browser's ImageDecoder,
  // which Node does not have.
  itSkipsWasm("decodes an animated image off the JS thread", async () => {
    const frames = await surface.eval(
      async (Skia, { bird }) => {
        const image = await Skia.AnimatedImage.MakeFromEncodedAsync(
          Skia.Data.fromBase64(bird)
        );
        return [image.getFrameCount(), image.getCurrentFrame() !== null];
      },
      { bird: BirdGIF }
    );
    expect(frames).toEqual([4, true]);
  });

  itSkipsWasm(
    "rejects bytes that are not an animated image with a SkiaDecodeError",
    async () => {
      const error = await surface.eval(async (Skia) => {
        try {
          await Skia.AnimatedImage.MakeFromEncodedAsync(
            Skia.Data.fromBytes(new Uint8Array([1, 2, 3, 4]))
          );
          return null;
        } catch (e) {
          const { name, message, format } = e as Error & { format?: string };
          return { name, message, format };
        }
      });
      expect(error).toEqual({
        name: "SkiaDecodeError",
        message: "Could not decode the animated image",
        format: "animated-image",
      });
    }
  );
});

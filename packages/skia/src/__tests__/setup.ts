import path from "path";
import fs from "fs";

import { PNG } from "pngjs";
import blazediff from "@blazediff/core";
import { diff } from "jest-diff";

import type { Skia, SkSurface, SkImage } from "../skia/types";
import { AlphaType, ColorType } from "../skia/types";

import { CPU, WASM } from "./TestSkia";

export const E2E = process.env.E2E === "true";
export const CI = process.env.CI === "true";
export const WEB = process.env.WEB === "true";
export const itFailsE2e = E2E ? it.failing : it;
export const itSkipsCanvasKit = WEB || !E2E ? it.skip : it;
// On devices: what the web does not do, or does its own way.
export const itRunsE2eOnly = E2E && !WEB ? it : it.skip;
// On devices and in the browser, and not in Node.
export const itRunsE2eAndWeb = E2E ? it : it.skip;
export const itRunsNodeOnly = E2E ? it.skip : it;
export const itRunsCIAndNodeOnly = CI || !E2E ? it : it.skip;
export { WASM };
// What skia-wasm does not do yet on the web (decoding images synchronously,
// encoding them), or what tests CanvasKit itself.
export const itSkipsWasm = WASM ? it.skip : it;
export const describeSkipsWasm = WASM ? describe.skip : describe;

// Whether the object behind an object of the web API was freed: CanvasKit's
// handles report it with isDeleted(), skia-wasm's objects let go of their
// pointer.
export const isDeleted = (obj: unknown) => {
  const host = obj as { ref?: { isDeleted: () => boolean }; pointer?: number };
  return host.ref !== undefined ? host.ref.isDeleted() : host.pointer === 0;
};

export const docPath = (relPath: string) =>
  path.resolve(process.cwd(), `../../apps/docs/public/img/${relPath}`);

// The images of the tests are PNG files, decoded and encoded with pngjs: the
// test suite does not depend on the image codecs of Skia. The JPEG photos of
// skia/__tests__/assets have PNG copies for it (oslo and zurich downscaled to
// 1024 px).

/** An image from the bytes of a PNG file. */
export const decodePNG = (Skia: Skia, bytes: Uint8Array): SkImage => {
  const png = PNG.sync.read(Buffer.from(bytes));
  const image = Skia.Image.MakeRaster(
    {
      width: png.width,
      height: png.height,
      colorType: ColorType.RGBA_8888,
      alphaType: AlphaType.Unpremul,
    },
    Skia.Data.fromBytes(new Uint8Array(png.data)),
    png.width * 4
  );
  if (image === null) {
    throw new Error("Could not make an image from the PNG");
  }
  return image;
};

/** An image from a base64 PNG, as images come back from a device. */
export const decodeBase64PNG = (Skia: Skia, base64: string) =>
  decodePNG(Skia, Buffer.from(base64, "base64"));

/** The pixels of an image as a PNG file. */
export const encodePNG = async (image: SkImage) => {
  const width = image.width();
  const height = image.height();
  const pixels = await image.readPixels(0, 0, {
    width,
    height,
    colorType: ColorType.RGBA_8888,
    alphaType: AlphaType.Unpremul,
  });
  if (pixels === null) {
    throw new Error("Could not read the pixels of the image");
  }
  const png = new PNG({ width, height });
  png.data = Buffer.from(pixels.buffer, pixels.byteOffset, pixels.byteLength);
  return PNG.sync.write(png);
};

// Asynchronous: the snapshot is encoded by a promise, and it must not be
// disposed before then.
export const processResult = async (
  surface: SkSurface,
  relPath: string,
  overwrite = false
) => {
  surface.flush();
  using image = surface.makeImageSnapshot();
  surface.getCanvas().clear(Float32Array.of(0, 0, 0, 0));
  const result = await checkImage(image, relPath, { overwrite });
  return result;
};

interface CheckImageOptions {
  maxPixelDiff?: number;
  threshold?: number;
  overwrite?: boolean;
  mute?: boolean;
  shouldFail?: boolean;
}

// On Github Action, the image decoding is slightly different
// all tests that show the oslo.jpg have small differences but look ok
const defaultCheckImageOptions = {
  maxPixelDiff: 200,
  threshold: 0.1,
  overwrite: false,
  mute: false,
  shouldFail: false,
};

// Graphite (skia-wasm) and CanvasKit can differ by a few pixels, in the
// sampling of a downscaled image for instance. With SKIA_BACKEND=wasm, a
// reference foo.wasm.png next to foo.png takes its place. On the CPU, it
// is foo.cpu.png: skia-wasm draws closer to CanvasKit there.
//
// The web runs the same CanvasKit as Node: a reference per platform, foo-web.png,
// is only there when WebGL draws it differently (the edges of glyphs), and is
// foo-node.png otherwise.
const referencePath = (p: string) => {
  if (WEB && p.endsWith("-web.png")) {
    const node = p.replace(/-web\.png$/, "-node.png");
    return !fs.existsSync(p) && fs.existsSync(node) ? node : p;
  }
  if (!WASM) {
    return p;
  }
  const wasm = p.replace(/\.png$/, CPU ? ".cpu.png" : ".wasm.png");
  return fs.existsSync(wasm) ? wasm : p;
};

export const checkImage = async (
  image: SkImage,
  relPath: string,
  opts?: CheckImageOptions
) => {
  const options = { ...defaultCheckImageOptions, ...opts };
  const { overwrite, threshold, mute, maxPixelDiff, shouldFail } = options;
  const png = await encodePNG(image);
  const p = referencePath(path.resolve(__dirname, relPath));
  if (fs.existsSync(p) && !overwrite) {
    const ref = fs.readFileSync(p);
    const baseline = PNG.sync.read(ref);
    const toTest = PNG.sync.read(Buffer.from(png));
    const diffImage = new PNG({
      width: baseline.width,
      height: baseline.height,
    });
    if (baseline.width !== toTest.width || baseline.height !== toTest.height) {
      throw new Error(
        `Image sizes don't match: ${baseline.width}x${baseline.height} vs ${toTest.width}x${toTest.height}`
      );
    }
    const diffPixelsCount = blazediff(
      baseline.data,
      toTest.data,
      diffImage.data,
      baseline.width,
      baseline.height,
      { threshold }
    );
    if (!mute) {
      if (diffPixelsCount > maxPixelDiff && !shouldFail) {
        console.log(`${p} didn't match`);
        fs.writeFileSync(`${p}.test.png`, PNG.sync.write(toTest));
        //fs.writeFileSync(`${p}-diff-test.png`, PNG.sync.write(diffImage));
      }
      if (shouldFail) {
        expect(diffPixelsCount).not.toBeLessThanOrEqual(maxPixelDiff);
      } else {
        expect(diffPixelsCount).toBeLessThanOrEqual(maxPixelDiff);
      }
    }
    return diffPixelsCount;
  } else if (CI && !overwrite) {
    // On CI a missing reference would let the check pass without comparing
    // anything, so the image goes where the workflows upload failed checks.
    fs.writeFileSync(`${p}.test.png`, png);
    throw new Error(
      `${relPath} has no reference image; this run's image is ${relPath}.test.png`
    );
  } else {
    fs.writeFileSync(p, png);
  }
  return 0;
};

declare global {
  namespace jest {
    interface Matchers<R> {
      /**
       * Checks if values are approximately equal within the given tolerance.
       * Works with:
       * - Single numbers
       * - Arrays of numbers
       * - Float32Arrays
       * - SVG path strings (compares numeric values with tolerance)
       *
       * @param expected - The expected value to compare against
       * @param tolerance - The maximum allowed difference between elements (default: 0.01)
       */
      toBeApproximatelyEqual(
        expected: number | number[] | Float32Array | string,
        tolerance?: number
      ): R;
    }
  }
}

expect.extend({
  toBeApproximatelyEqual(_received, _argument, tolerance = 0.01) {
    // Handle SVG path strings
    if (typeof _received === "string" && typeof _argument === "string") {
      // Parse SVG path strings to extract numerical values
      const parsePathString = (pathStr: string): number[] => {
        // Extract all numeric values (including decimals) from the path string
        const numbers = pathStr.match(/-?\d+(?:\.\d+)?/g) || [];
        return numbers.map(Number);
      };

      const receivedPoints = parsePathString(_received);
      const argumentPoints = parsePathString(_argument);

      if (receivedPoints.length !== argumentPoints.length) {
        return {
          pass: false,
          message: () =>
            `SVG paths have different number of points: ${receivedPoints.length} vs ${argumentPoints.length}`,
        };
      }

      for (let i = 0; i < receivedPoints.length; i++) {
        if (
          isNaN(receivedPoints[i]) ||
          isNaN(argumentPoints[i]) ||
          Math.abs(receivedPoints[i] - argumentPoints[i]) > tolerance
        ) {
          return {
            pass: false,
            message: () =>
              `SVG path points differ more than ${tolerance} at position ${i}: ${receivedPoints[i]} vs ${argumentPoints[i]}`,
          };
        }
      }

      return { pass: true, message: () => "SVG paths are approximately equal" };
    }

    // Original logic for numbers and arrays
    const received =
      Array.isArray(_received) || _received instanceof Float32Array
        ? _received
        : [_received];
    const argument =
      Array.isArray(_argument) || _received instanceof Float32Array
        ? _argument
        : [_argument];
    if (received.length !== argument.length) {
      return { pass: false, message: () => "Arrays have different lengths" };
    }

    for (let i = 0; i < received.length; i++) {
      if (
        isNaN(argument[i]) ||
        isNaN(received[i]) ||
        Math.abs(received[i] - argument[i]) > tolerance
      ) {
        const diffString = diff(received, argument);
        return {
          pass: false,
          message: () => `Element at index ${i} differ more than ${tolerance}:
${diffString}`,
        };
      }
    }
    return { pass: true, message: () => "Arrays are approximately equal" };
  },
});

// Export empty object to make this a module
export {};

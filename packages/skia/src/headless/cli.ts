import fs from "fs";
import Module from "module";
import path from "path";
import { parseArgs } from "util";

import type { ComponentType, ReactNode } from "react";
import { Component, createElement, isValidElement } from "react";

import { bundle } from "./bundle";

import * as Headless from ".";

const USAGE = `Usage: react-native-skia render <file> [options]

Draws the default export of a file, a React component or element, to an image.
A component gets the props width and height.

Options:
  -o, --output <path>  PNG, JPEG or WebP file to write (default: <file>.png)
  --width <number>     Width of the drawing (default: 256)
  --height <number>    Height of the drawing (default: 256)
  --scale <number>     Pixels per point, such as 3 for a phone (default: 1)
  --canvaskit          Draw with CanvasKit on the CPU, in place of Graphite
  -h, --help           Show this help
`;

const GLOBAL_NAME = "__reactNativeSkiaHeadless";

const FORMATS: Record<string, Headless.ImageFormat | undefined> = {
  ".png": Headless.ImageFormat.PNG,
  ".jpg": Headless.ImageFormat.JPEG,
  ".jpeg": Headless.ImageFormat.JPEG,
  ".webp": Headless.ImageFormat.WEBP,
};

const positive = (name: string, value: string) => {
  const result = Number(value);
  if (!(result > 0 && Number.isFinite(result))) {
    throw new Error(`--${name} must be a positive number, got "${value}"`);
  }
  return result;
};

const parse = (args: string[]) => {
  const { values, positionals } = parseArgs({
    args,
    allowPositionals: true,
    options: {
      output: { type: "string", short: "o" },
      width: { type: "string", default: "256" },
      height: { type: "string", default: "256" },
      scale: { type: "string", default: "1" },
      canvaskit: { type: "boolean", default: false },
      help: { type: "boolean", short: "h", default: false },
    },
  });
  if (values.help) {
    return null;
  }
  const [command, file, ...rest] = positionals;
  if (command !== "render" || file === undefined || rest.length > 0) {
    throw new Error(`Expected one file to render\n\n${USAGE}`);
  }
  const output = values.output ?? `${path.parse(file).name}.png`;
  const format = FORMATS[path.extname(output).toLowerCase()];
  if (format === undefined) {
    throw new Error(`${output} must end with .png, .jpg, .jpeg or .webp`);
  }
  return {
    file: path.resolve(file),
    output,
    format,
    width: positive("width", values.width),
    height: positive("height", values.height),
    scale: positive("scale", values.scale),
    canvasKit: values.canvaskit,
  };
};

// What a drawing can import from react-native-skia: the headless module, and
// the helpers that only need the Skia object.
const loadExports = async () => {
  const { Skia } = Headless.getSkiaExports();
  // Where the modules below find it, as on native.
  global.SkiaApi = Skia;
  const helpers = await Promise.all([
    import("../skia/core/Matrix"),
    import("../skia/core/Picture"),
    import("../skia/core/Rect"),
    import("../skia/core/RRect"),
    import("../skia/core/Vector"),
  ]);
  const all: Record<string, unknown> = Object.assign({}, Headless, ...helpers, {
    Skia,
  });
  delete all.default;
  return all;
};

// The stack of an error, down to the last line of the drawing.
const drawingError = (file: string, error: unknown) => {
  const lines = String((error as Error)?.stack ?? error).split("\n");
  const end = lines.findIndex((line) =>
    /node_modules|\(node:|cli\./.test(line)
  );
  const stack = lines.slice(0, end === -1 ? undefined : Math.max(end, 1));
  return new Error(`${file} failed to draw\n\n${stack.join("\n")}`);
};

const loadDrawing = async (file: string) => {
  const exported = await loadExports();
  Object.assign(globalThis, { [GLOBAL_NAME]: exported });
  const code = await bundle(file, GLOBAL_NAME, Object.keys(exported));
  // Errors point to the source of the drawing.
  process.setSourceMapsEnabled(true);
  const module = new Module(file) as Module & {
    _compile(code: string, filename: string): void;
  };
  module.filename = file;
  try {
    module._compile(code, file);
  } catch (e) {
    throw drawingError(file, e);
  }
  return module.exports.default as unknown;
};

const toElement = (drawing: unknown, width: number, height: number) => {
  if (isValidElement(drawing)) {
    return drawing;
  }
  // An object is a component of memo().
  if (
    typeof drawing === "function" ||
    (typeof drawing === "object" && drawing !== null && "$$typeof" in drawing)
  ) {
    return createElement(
      drawing as ComponentType<{ width: number; height: number }>,
      { width, height }
    );
  }
  throw new Error(
    "The file must have a React component or element as its default export"
  );
};

const thrown = new Set<unknown>();

// React doesn't reject when a component throws: it would draw nothing.
class ErrorBoundary extends Component<{ children: ReactNode }> {
  state = { failed: false };

  static getDerivedStateFromError(error: unknown) {
    thrown.add(error);
    return { failed: true };
  }

  render() {
    return this.state.failed ? null : this.props.children;
  }
}

// Without the errors that the command reports itself: React logs them with
// the whole state of the component.
const logWithoutThrown = () => {
  const { error: log } = console;
  console.error = (...args: unknown[]) => {
    if (!thrown.has(args[0])) {
      log(...args);
    }
  };
};

const load = async (canvasKit: boolean) => {
  if (canvasKit) {
    return Headless.LoadSkiaViaCanvasKitHeadless();
  }
  try {
    return await Headless.LoadSkiaHeadless();
  } catch (e) {
    throw new Error(
      `${(e as Error).message}\n\nTo draw on the CPU without them, add --canvaskit.`
    );
  }
};

const render = async (options: NonNullable<ReturnType<typeof parse>>) => {
  const { file, output, format, width, height, scale, canvasKit } = options;
  if (!fs.existsSync(file)) {
    throw new Error(`${file} doesn't exist`);
  }
  await load(canvasKit);
  const element = toElement(await loadDrawing(file), width, height);
  const size = [Math.ceil(width * scale), Math.ceil(height * scale)] as const;
  const surface = Headless.makeOffscreenSurface(...size);
  surface.getCanvas().scale(scale, scale);
  logWithoutThrown();
  const image = await Headless.drawOffscreen(
    surface,
    createElement(ErrorBoundary, null, element)
  );
  if (thrown.size > 0) {
    throw drawingError(file, [...thrown][0]);
  }
  fs.mkdirSync(path.dirname(output), { recursive: true });
  fs.writeFileSync(output, await image.encodeToBytes(format));
  image.dispose();
  surface.dispose();
  console.log(
    `Wrote ${output} (${size.join("x")}) with ${canvasKit ? "CanvasKit" : "Graphite"}`
  );
};

export const main = async (args: string[]) => {
  try {
    const options = parse(args);
    if (options === null) {
      console.log(USAGE);
      return;
    }
    await render(options);
  } catch (e) {
    console.error(e instanceof Error ? e.message : e);
    process.exitCode = 1;
  }
};

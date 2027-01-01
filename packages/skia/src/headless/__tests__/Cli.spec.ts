import { spawnSync } from "child_process";
import fs from "fs";
import os from "os";
import path from "path";
import { pathToFileURL } from "url";

import { PNG } from "pngjs";

const CANVASKIT = process.env.SKIA_BACKEND !== "wasm";
const TSX = pathToFileURL(require.resolve("tsx")).href;
const CLI = `require(${JSON.stringify(path.join(__dirname, "../cli.ts"))}).main(process.argv.slice(1))`;

let dir: string;

// In a process of its own, as it runs: jest has its own module loader.
const render = (source: string, ...args: string[]) => {
  fs.writeFileSync(path.join(dir, "drawing.tsx"), source);
  const { status, stdout, stderr } = spawnSync(
    process.execPath,
    [
      ...["--import", TSX, "-e", CLI, "--"],
      ...["render", "drawing.tsx", ...args],
      ...(CANVASKIT ? ["--canvaskit"] : []),
    ],
    { cwd: dir, encoding: "utf8" }
  );
  return { status, stdout, stderr };
};

const pixel = (png: PNG, x: number, y: number) =>
  Array.from(png.data.subarray((y * png.width + x) * 4).subarray(0, 4));

describe("Command line", () => {
  beforeEach(() => {
    dir = fs.mkdtempSync(path.join(os.tmpdir(), "rnskia-cli-"));
  });
  afterEach(() => {
    fs.rmSync(dir, { recursive: true });
  });

  it("draws a component with the imports of an app", () => {
    // As in a React Native project: its tsconfig keeps the JSX.
    fs.writeFileSync(
      path.join(dir, "tsconfig.json"),
      JSON.stringify({
        compilerOptions: { jsx: "react-native", paths: { "@/*": ["./*"] } },
      })
    );
    fs.writeFileSync(path.join(dir, "color.ts"), 'export const red = "red";');
    const { status, stdout, stderr } = render(
      `import { useMemo } from "react";
       import { Circle, Fill, Skia, vec } from "react-native-skia";
       import { red } from "@/color";
       const paint = Skia.Paint();
       paint.setColor(Skia.Color(red));
       export default ({ width, height }: { width: number; height: number }) => {
         const c = useMemo(() => vec(width / 2, height / 2), [width, height]);
         return (
           <>
             <Fill color="white" />
             <Circle c={c} r={10} paint={paint} />
           </>
         );
       };`,
      ...["--width", "40", "--height", "20", "--scale", "2", "-o", "out/a.png"]
    );
    expect({ status, stderr }).toEqual({ status: 0, stderr: "" });
    expect(stdout).toContain("Wrote out/a.png (80x40)");
    const png = PNG.sync.read(fs.readFileSync(path.join(dir, "out/a.png")));
    expect([png.width, png.height]).toEqual([80, 40]);
    expect(pixel(png, 40, 20)).toEqual([255, 0, 0, 255]);
    expect(pixel(png, 2, 2)).toEqual([255, 255, 255, 255]);
  }, 60000);

  it("draws an element, as a JPEG", () => {
    const { status, stderr } = render(
      `import { Fill } from "react-native-skia";
       export default <Fill color="red" />;`,
      ...["-o", "a.jpg"]
    );
    expect({ status, stderr }).toEqual({ status: 0, stderr: "" });
    const jpeg = fs.readFileSync(path.join(dir, "a.jpg"));
    expect(Array.from(jpeg.subarray(0, 2))).toEqual([0xff, 0xd8]);
  }, 60000);

  it.each([
    [
      "a component throws",
      `export default () => {\n  throw new Error("Boom");\n};`,
      // Where it threw, in the source.
      "drawing.tsx:2:",
    ],
    ["the file throws", `\nthrow new Error("Boom");`, "drawing.tsx:2:"],
    [
      "there is nothing to draw",
      "export const a = 1;",
      "must have a React component or element as its default export",
    ],
    [
      "it draws a Canvas",
      `import { Canvas } from "react-native-skia";
       export default () => <Canvas />;`,
      "There is no <Canvas> in Node",
    ],
    [
      "it needs React Native",
      `import { View } from "react-native";
       export default () => <View />;`,
      "react-native is not available in Node",
    ],
  ])(
    "fails when %s",
    (_, source, message) => {
      const { status, stderr } = render(source);
      expect(stderr).toContain(message);
      expect(stderr).not.toContain("node_modules");
      expect(status).toBe(1);
      expect(fs.existsSync(path.join(dir, "drawing.png"))).toBe(false);
    },
    60000
  );
});

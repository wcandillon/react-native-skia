import { execFileSync } from "child_process";
import fs from "fs";
import os from "os";
import path from "path";

const script = path.resolve(__dirname, "../setup-canvaskit.js");
const metro = "public/canvaskit.wasm";
const webpack = "web/static/js/canvaskit.wasm";

describe("setup-skia-web", () => {
  let project: string;

  beforeEach(() => {
    project = fs.mkdtempSync(path.join(os.tmpdir(), "skia-web-"));
  });

  afterEach(() => {
    fs.rmSync(project, { recursive: true, force: true });
  });

  const writeFile = (name: string, content: object) => {
    const file = path.join(project, name);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, JSON.stringify(content));
  };

  // Returns where the script copies the file.
  const setup = (...args: string[]) => {
    execFileSync(process.execPath, [script, ...args], { cwd: project });
    return [metro, webpack, "assets/canvaskit.wasm"].filter((file) =>
      fs.existsSync(path.join(project, file))
    );
  };

  it("uses the bundler of the Expo config", () => {
    writeFile("app.json", { expo: { web: { bundler: "metro" } } });
    expect(setup()).toEqual([metro]);
  });

  it("uses webpack when the Expo config asks for it", () => {
    writeFile("app.json", { expo: { web: { bundler: "webpack" } } });
    expect(setup()).toEqual([webpack]);
  });

  // Expected failure: a fix was proposed in #4630.
  it.failing("uses metro for an Expo config without a bundler", () => {
    writeFile("app.json", { expo: { web: { output: "static" } } });
    expect(setup()).toEqual([metro]);
  });

  it("uses webpack without a bundler when @expo/webpack-config is there", () => {
    writeFile("app.json", { expo: {} });
    writeFile("node_modules/@expo/webpack-config/package.json", {
      name: "@expo/webpack-config",
    });
    expect(setup()).toEqual([webpack]);
  });

  it("uses webpack outside of Expo", () => {
    expect(setup()).toEqual([webpack]);
  });

  it("uses the folder it is given", () => {
    writeFile("app.json", { expo: {} });
    expect(setup("assets")).toEqual(["assets/canvaskit.wasm"]);
  });
});

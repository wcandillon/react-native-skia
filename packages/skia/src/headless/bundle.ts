import type { Plugin } from "esbuild";

const NAMESPACE = "react-native-skia-headless";

const importEsbuild = async () => {
  try {
    return await import("esbuild");
  } catch (e) {
    throw new Error(
      `The command line needs the package esbuild: install it with "npm install --save-dev esbuild". (${
        e instanceof Error ? e.message : e
      })`
    );
  }
};

/**
 * In a drawing, "react-native-skia" is the headless module that the command
 * has loaded, and React is the instance that renders it.
 */
const headless = (globalName: string, exportNames: string[]): Plugin => ({
  name: NAMESPACE,
  setup(build) {
    build.onResolve({ filter: /^react-native-skia(\/.*)?$/ }, () => ({
      path: "react-native-skia",
      namespace: NAMESPACE,
    }));
    // By name, so that importing what isn't there fails to compile.
    build.onLoad({ filter: /.*/, namespace: NAMESPACE }, () => ({
      contents: `export const { ${exportNames.join(", ")} } = globalThis[${JSON.stringify(globalName)}];`,
    }));
    build.onResolve({ filter: /^react(\/jsx-(dev-)?runtime)?$/ }, (args) => ({
      path: require.resolve(args.path),
      external: true,
    }));
    build.onResolve(
      { filter: /^react-native(-reanimated|-worklets)?(\/.*)?$/ },
      (args) => ({
        errors: [
          {
            text: `${args.path} is not available in Node: move the drawing to a file that doesn't import it`,
          },
        ],
      })
    );
  },
});

/**
 * Compiles a drawing and what it imports to one CommonJS module, which reads
 * the exports of react-native-skia from `globalThis[globalName]`.
 */
export const bundle = async (
  file: string,
  globalName: string,
  exportNames: string[]
) => {
  const { build, formatMessages } = await importEsbuild();
  const result = await build({
    entryPoints: [file],
    bundle: true,
    write: false,
    platform: "node",
    format: "cjs",
    jsx: "automatic",
    sourcemap: "inline",
    logLevel: "silent",
    define: { __DEV__: "true" },
    plugins: [headless(globalName, exportNames)],
  }).catch(async (e) => {
    if (!Array.isArray(e?.errors)) {
      throw e;
    }
    const messages = await formatMessages(e.errors, { kind: "error" });
    const hint = messages.some((m) => m.includes('for import "Canvas"'))
      ? "\nThere is no <Canvas> in Node: export what you draw inside of it."
      : "";
    throw new Error(
      `Could not compile ${file}\n\n${messages.join("").trim()}${hint}`
    );
  });
  return result.outputFiles[0].text;
};

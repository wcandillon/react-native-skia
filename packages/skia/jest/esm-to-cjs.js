/**
 * Jest runs CommonJS: skia-wasm and webgpu are ES modules, which read
 * import.meta.url. esbuild turns them into CommonJS with an import.meta.url
 * of their file. A project that uses this transformer installs esbuild.
 */
const { transformSync } = require("esbuild");

module.exports = {
  process(source, filename) {
    const { code } = transformSync(source, {
      format: "cjs",
      loader: "js",
      target: "node20",
      sourcefile: filename,
      define: { "import.meta.url": "__importMetaUrl" },
    });
    // In a function of its own: an ES module may declare __dirname, which
    // the CommonJS wrapper already does.
    return {
      code: `(function () {\nconst __importMetaUrl = require("url").pathToFileURL(__filename).href;\n${code}\n})();`,
    };
  },
};

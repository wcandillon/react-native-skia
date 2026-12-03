// The benchmark scenes on the web, in Chrome: frames per second and main
// thread time per frame, measured by Chrome itself (Performance.getMetrics).
//
//   node benchmarks/web.mjs --url http://localhost:8091 --label skia-wasm
//
// The example app must be served (`yarn web`). Chrome runs headed: a hidden
// page gets no animation frames. Results land in benchmarks/results/.
import fs from "fs";
import path from "path";
import { createRequire } from "module";
import { fileURLToPath } from "url";

const require = createRequire(import.meta.url);
const { chromium } = require("playwright");

const args = Object.fromEntries(
  process.argv
    .slice(2)
    .reduce((pairs, arg, i, all) => {
      if (arg.startsWith("--")) {
        pairs.push([arg.slice(2), all[i + 1]]);
      }
      return pairs;
    }, [])
);
const url = args.url ?? "http://localhost:8081";
const label = args.label ?? "local";
const scenes = (
  args.scenes ??
  "shapes,shapeBlob,images,shader,pattern,paths,text,textSlide"
).split(",");
const settleMs = Number(args.settle ?? 4000);
const measureMs = Number(args.measure ?? 10000);
const reps = Number(args.reps ?? 1);
// --prod 1: the production bundle (dev=false, minified) instead of the one
// index.html asks for.
const prod = args.prod === "1";

const browser = await chromium.launch({
  channel: "chrome",
  headless: false,
  args: ["--enable-unsafe-webgpu", "--disable-gpu-vsync=false"],
});

const metric = (metrics, name) =>
  metrics.find((m) => m.name === name)?.value ?? 0;

const runScene = async (scene) => {
  const page = await browser.newPage({
    viewport: { width: 430, height: 932 },
    screen: { width: 430, height: 932 },
    deviceScaleFactor: 2,
  });
  const errors = [];
  page.on("pageerror", (e) => errors.push(e.message));
  if (prod) {
    await page.route(/index\.bundle\?/, async (route) => {
      const bundle = route
        .request()
        .url()
        .replace("dev=true", "dev=false")
        .replace("lazy=true", "lazy=false&minify=true");
      const response = await page.request.fetch(bundle, { timeout: 600_000 });
      await route.fulfill({ response });
    });
  }
  const cdp = await page.context().newCDPSession(page);
  await cdp.send("Performance.enable");
  await page.goto(`${url}/benchmark?scene=${scene}`, { timeout: 600_000 });
  await page.waitForFunction(() => Array.isArray(window.__benchFrames), null, {
    timeout: 120_000,
  });
  await page.waitForTimeout(settleMs);
  const before = (await cdp.send("Performance.getMetrics")).metrics;
  const frames0 = await page.evaluate(() => window.__benchFrames.length);
  await page.waitForTimeout(measureMs);
  const after = (await cdp.send("Performance.getMetrics")).metrics;
  const timestamps = await page.evaluate(
    (start) => window.__benchFrames.slice(start),
    frames0
  );
  await page.close();
  const frames = timestamps.length;
  const seconds = (timestamps[frames - 1] - timestamps[0]) / 1000;
  const intervals = timestamps.slice(1).map((t, i) => t - timestamps[i]);
  intervals.sort((a, b) => a - b);
  const task =
    (metric(after, "TaskDuration") - metric(before, "TaskDuration")) * 1000;
  const script =
    (metric(after, "ScriptDuration") - metric(before, "ScriptDuration")) *
    1000;
  return {
    scene,
    fps: frames > 1 ? (frames - 1) / seconds : 0,
    p95FrameMs: intervals[Math.floor(intervals.length * 0.95)] ?? null,
    mainMsPerFrame: frames > 0 ? task / frames : null,
    scriptMsPerFrame: frames > 0 ? script / frames : null,
    errors,
  };
};

const results = [];
console.log(`${label}: ${prod ? "production" : "development"} bundle`);
for (let rep = 0; rep < reps; rep++) {
  for (const scene of scenes) {
    let result;
    try {
      result = await runScene(scene);
    } catch (error) {
      // A page closed under the run, say: measure the next scene.
      console.log(`${label} ${scene}: failed, ${String(error).split("\n")[0]}`);
      continue;
    }
    console.log(
      `${label} ${scene}: ${result.fps.toFixed(1)} fps, main ${result.mainMsPerFrame?.toFixed(2)} ms/frame (script ${result.scriptMsPerFrame?.toFixed(2)})${result.errors.length ? `, errors: ${result.errors[0]}` : ""}`
    );
    results.push({ rep, ...result });
  }
}
await browser.close();

const dir = path.join(path.dirname(fileURLToPath(import.meta.url)), "results");
fs.mkdirSync(dir, { recursive: true });
const file = path.join(
  dir,
  `${label}-web-${new Date().toISOString().slice(0, 10)}.json`
);
fs.writeFileSync(file, JSON.stringify({ label, url, prod, results }, null, 2));
console.log(`✅ ${file}`);

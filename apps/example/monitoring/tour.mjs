// Opens the examples one by one on a phone or a simulator, each in a launch of
// its own, so that a crash is charged to one screen. The app reports what it
// measures itself (src/monitoring); this script only drives it, and reads why
// it died from the system log. See README.md.
import { execFile } from "node:child_process";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { createServer } from "node:http";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";

const here = dirname(fileURLToPath(import.meta.url));
const { values: args } = parseArgs({
  options: {
    platform: { type: "string", default: "android" },
    device: { type: "string" },
    app: { type: "string", default: "com.reactnativeskia.example" },
    // The port of this script. The app always asks for RETINE_TOUR_PORT, 4260:
    // on Android it is forwarded, so that several phones can run at once.
    port: { type: "string", default: "4260" },
    "app-port": { type: "string", default: "4260" },
    // The address to listen on: for an iPhone, the RETINE_TOUR_HOST of its bundle.
    host: { type: "string", default: "127.0.0.1" },
    seconds: { type: "string", default: "8" },
    screens: { type: "string" },
    label: { type: "string", default: "local" },
    // Where to forward the reports of an app bundled with
    // RETINE_ENDPOINT=http://localhost:4260/ingest, for a phone without network.
    relay: { type: "string" },
    // Put before the crashes reported, to tell a build made to reproduce one.
    note: { type: "string", default: "" },
    // Take a screenshot of each screen instead of touching it. Without --relay
    // nothing is reported, so that it does not weigh on the timings.
    screenshots: { type: "boolean", default: false },
  },
});
const { platform, device, app } = args;
const out = join(here, "results");
mkdirSync(out, { recursive: true });
const port = Number(args.port);
const seconds = Number(args.seconds);
if (!device) {
  throw new Error(
    "--device is required: an adb serial, or the UDID of a simulator or iPhone"
  );
}

// The screens that need a person, another app or the web are left out.
const SKIPPED = [
  "API/List",
  "API/FirstFrameEmpty",
  "Benchmark",
  "Home",
  "Tests",
];
const allScreens = () => {
  const names = (file, pattern) =>
    [...readFileSync(join(here, "..", file), "utf8").matchAll(pattern)].map(
      (m) => m[1]
    );
  const top = names("src/App.tsx", /<Stack\.Screen\s[^>]*?name="(\w+)"/gs);
  const api = names(
    "src/Examples/API/index.tsx",
    /<Stack\.Screen\s[^>]*?name="(\w+)"/gs
  )
    .filter((name) => !name.startsWith("Web"))
    .map((name) => `API/${name}`);
  return [...top.filter((name) => name !== "API"), ...api].filter(
    (name) => !SKIPPED.includes(name)
  );
};
const screens = args.screens ? args.screens.split(",") : allScreens();

const sleep = (s) => new Promise((resolve) => setTimeout(resolve, s * 1000));
const run = (command, ...rest) =>
  new Promise((resolve) =>
    execFile(command, rest, { maxBuffer: 1 << 28 }, (error, stdout) =>
      resolve(error ? "" : stdout)
    )
  );
const sh = (command) => run("sh", "-c", command);
const adb = (...rest) => run("adb", "-s", device, ...rest);
const simctl = (...rest) => run("xcrun", "simctl", ...rest);

const android = {
  async start() {
    await adb("reverse", `tcp:${args["app-port"]}`, `tcp:${port}`);
    const scale = await adb(
      "shell",
      "settings get global transition_animation_scale"
    );
    if (Number(scale) === 0) {
      console.error(
        `${device} has its animations off: Reanimated skips them, so the ` +
          "examples it drives stay still"
      );
    }
  },
  async launch() {
    // Behind the lock screen a canvas has no window and presents nothing.
    if (
      (await adb("shell", "dumpsys", "window")).includes(
        "isKeyguardShowing=true"
      )
    ) {
      throw new Error(`${device} is locked`);
    }
    await adb("logcat", "-c");
    await adb(
      "shell",
      "am",
      "start",
      "-n",
      `${app}/com.microsoft.reacttestapp.MainActivity`
    );
  },
  alive: async () => (await adb("shell", "pidof", app)).trim() !== "",
  stop: () => adb("shell", "am", "force-stop", app),
  // Up and down in the middle of the screen, for the examples that follow a finger.
  async touch(until) {
    // As the screen is held: `wm size` stays the one in portrait.
    const [w, h] = (await adb("shell", "dumpsys", "window", "displays"))
      .match(/cur=(\d+)x(\d+)/)
      ?.slice(1)
      .map(Number) ?? [1080, 1920];
    const [x, a, b] = [w / 2, h * 0.6, h * 0.4].map(Math.round);
    for (let up = true; Date.now() < until; up = !up) {
      await adb("shell", "input", "swipe", x, up ? a : b, x, up ? b : a, "400");
    }
  },
  screenshot: (file) =>
    sh(`adb -s ${device} exec-out screencap -p > "${file}"`),
  async crash() {
    const log = await adb("logcat", "-d", "-b", "crash,main", "-v", "brief");
    const signal = log.match(/Fatal signal \d+ \((\w+)\)/)?.[1];
    const frames = [
      ...log.matchAll(
        /#\d+ pc \w+\s+\S*?([^/\s]+\.(?:so|apk|oat|odex))(?: \(([^+)]+))?/g
      ),
    ]
      .slice(0, 4)
      .map((m) => (m[2] ? `${m[1]} ${m[2]}` : m[1]));
    const java = log.match(
      /FATAL EXCEPTION[\s\S]*?\n[^\n]*?((?:\w+\.)+\w*(?:Exception|Error)[^\n]*)/
    )?.[1];
    return {
      reason: java ?? [signal, ...frames].filter(Boolean).join(" < "),
      log,
    };
  },
};
const ios = {
  start: async () => {},
  launch: () => simctl("launch", device, app),
  alive: async () =>
    (await simctl("spawn", device, "launchctl", "list")).includes(app),
  stop: () => simctl("terminate", device, app),
  touch: async () => {},
  screenshot: (file) => simctl("io", device, "screenshot", file),
  crash: async () => ({ reason: "", log: "" }),
};
const devicectl = (...rest) => run("xcrun", "devicectl", "device", ...rest);
const iphone = {
  start: async () => {},
  async launch() {
    const lock = await devicectl("info", "lockState", "--device", device);
    if (!lock.includes("passcodeRequired: false")) {
      throw new Error(`${device} is locked, or not connected`);
    }
    const launch = `xcrun devicectl device process launch --device ${device} ${app}`;
    const answer = await sh(`${launch} 2>&1; true`);
    if (!answer.includes("Launched application")) {
      throw new Error(answer);
    }
  },
  // devicectl lists processes by path, and ends them by pid.
  async pid() {
    const list = await devicectl("info", "processes", "--device", device);
    return list.match(/(\d+)\s+\S*\.app\/ReactTestApp\s/)?.[1];
  },
  alive: async () => (await iphone.pid()) !== undefined,
  async stop() {
    const pid = await iphone.pid();
    if (pid) {
      await devicectl("process", "terminate", "--device", device, "--pid", pid);
    }
  },
  touch: async () => {},
  // devicectl has no screenshots.
  screenshot: async () => {},
  crash: async () => ({ reason: "", log: "" }),
};
const target = { android, ios, iphone }[platform];

const relay = async ({ method, headers }, body, response) => {
  const forwarded = Object.fromEntries(
    ["content-type", "content-encoding", "user-agent", "authorization"]
      .concat(Object.keys(headers).filter((name) => name.startsWith("x-")))
      .filter((name) => headers[name])
      .map((name) => [name, headers[name]])
  );
  try {
    const answer = await fetch(args.relay, {
      method,
      headers: forwarded,
      body: body.length ? body : undefined,
    });
    if (!answer.ok) {
      console.error(`relay: ${answer.status} ${await answer.clone().text()}`);
    }
    response.writeHead(answer.status, {
      "content-type": answer.headers.get("content-type") ?? "application/json",
    });
    response.end(Buffer.from(await answer.arrayBuffer()));
  } catch (error) {
    console.error(`relay: ${error}`);
    response.writeHead(502);
    response.end();
  }
};

let stop = {};
let onVisit = () => {};
let onDone = () => {};
const server = createServer(async (request, response) => {
  const chunks = [];
  for await (const chunk of request) {
    chunks.push(chunk);
  }
  const body = Buffer.concat(chunks);
  if (request.url.startsWith("/ingest")) {
    if (args.relay) {
      await relay(request, body, response);
    } else {
      response.writeHead(204);
      response.end();
    }
  } else if (request.url === "/next") {
    response.end(JSON.stringify(stop));
    onVisit();
  } else {
    response.end("{}");
    onDone(body.length ? JSON.parse(body.toString()) : {});
  }
}).listen(port, args.host);

/** Resolves to what the app sent, or to null when it died or went quiet. */
const visit = async (next) => {
  stop = next;
  await target.stop();
  let result;
  const visited = new Promise((resolve) => (onVisit = resolve));
  onDone = (value) => (result = value);
  await target.launch();
  const opened = await Promise.race([
    visited.then(() => true),
    sleep(30).then(() => false),
  ]);
  if (!opened) {
    return { status: (await target.alive()) ? "no answer" : "crashed" };
  }
  const until = Date.now() + next.seconds * 1000;
  await sleep(next.seconds / 2);
  if (args.screenshots) {
    const name = `${args.label}-${next.screen.replace("/", "-")}.png`;
    await target.screenshot(join(out, name));
  } else {
    await target.touch(until - 500);
  }
  const deadline = until + 30_000;
  while (!result && Date.now() < deadline) {
    await sleep(0.5);
    if (!result && !(await target.alive())) {
      return { status: "crashed" };
    }
  }
  if (!result) {
    return { status: "hung" };
  }
  return { status: result.opened === false ? "not opened" : "ok", ...result };
};

/** Frames per second, and milliseconds per recording, over the measured part. */
const summarize = ({ before = [], after = [] }) => {
  let best = { fps: 0 };
  after.forEach((now, i) => {
    const then = before[i];
    if (!now || !then) {
      return;
    }
    const count = (name) => now.frames[name] - then.frames[name];
    const fps = (count("presented") * 1000) / (now.timestamp - then.timestamp);
    if (fps >= best.fps) {
      const recordings = count("recordingsCompleted");
      best = {
        fps: +fps.toFixed(1),
        missed: count("missedDeadlines"),
        recordMs: recordings
          ? +(count("totalRecordingTime") / recordings).toFixed(2)
          : null,
        submitMs: count("presented")
          ? +(count("totalSubmissionTime") / count("presented")).toFixed(2)
          : null,
        firstFrameMs: Math.round(now.frames.timeToFirstFrame ?? NaN) || null,
      };
    }
  });
  return { canvases: after.length, ...best };
};

const results = [];
await target.start();
let crash;
for (const screen of screens) {
  const result = await visit({ screen, seconds, crash });
  crash = undefined;
  const row = {
    screen,
    status: result.status,
    ...summarize(result),
    errors: result.errors ?? [],
  };
  if (result.status !== "ok") {
    await sleep(2);
    const { reason, log } = await target.crash();
    row.reason = reason;
    // The next launch reports a crash: this one is gone. An app that went quiet
    // stays out of the project, the phone or this script can be the reason.
    if (result.status === "crashed") {
      crash = `${args.note}Crash on ${screen}${reason ? `: ${reason}` : ""}`;
    }
    writeFileSync(
      join(out, `${args.label}-${screen.replace("/", "-")}.log`),
      log
    );
  }
  results.push(row);
  console.log(
    JSON.stringify({
      ...row,
      errors: row.errors.map(
        (e) => `${e.type} x${e.count}: ${e.message.slice(0, 200)}`
      ),
    })
  );
  writeFileSync(
    join(out, `${args.label}.json`),
    JSON.stringify(results, null, 2)
  );
}
if (crash) {
  await visit({ screen: "", seconds: 0, crash });
}
await target.stop();
server.close();

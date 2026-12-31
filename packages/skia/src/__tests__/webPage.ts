import type { Browser } from "playwright";

// The device of the e2e tests on the web (WEB=true): a page of Chromium on
// the Tests screen of the example app, which `yarn web` serves in
// apps/example. The page finds the test server through its URL, so several
// runs (the shards of the suite) can share one dev server.
let browser: Browser | null = null;

const webURL = () => process.env.E2E_WEB_URL ?? "http://localhost:8081";

export const openWebPage = async (port: number) => {
  const { chromium } = await import("playwright");
  browser = await chromium.launch();
  const page = await browser.newPage({
    viewport: { width: 1024, height: 1700 },
    deviceScaleFactor: 1,
  });
  // The first error explains a page that never connects.
  page.on("pageerror", (error) => {
    console.error(`[web page] ${error.stack ?? error.message}`);
  });
  await page.goto(`${webURL()}/test?e2ePort=${port}`, {
    // Metro builds the bundle on the first request.
    timeout: 300 * 1000,
    waitUntil: "commit",
  });
};

export const closeWebPage = async () => {
  await browser?.close();
  browser = null;
};

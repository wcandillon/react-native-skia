import { execFileSync } from "child_process";

import { testPort } from "./globalSetup";
import { closeWebPage } from "./webPage";

// Left on the device, the mapping keeps a retrying app reaching this machine.
const removeReversedPort = (port: number) => {
  try {
    execFileSync("adb", ["reverse", "--remove", `tcp:${port}`], {
      stdio: "ignore",
    });
  } catch {
    // Not an Android run, or adb is unavailable.
  }
};

const globalTeardown = async () => {
  if (process.env.E2E !== "true") {
    return;
  }
  global.testServer.clients.forEach((client) => client.close());
  global.testServer.close();
  if (process.env.WEB === "true") {
    await closeWebPage();
    return;
  }
  removeReversedPort(testPort());
};

// eslint-disable-next-line import/no-default-export
export default globalTeardown;

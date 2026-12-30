import { observedCanvases } from "@retine/react-native";
import { useEffect } from "react";
import { Skia } from "react-native-skia";

import { navigationRef } from "./navigation";
import { reportGPUErrors, retine } from "./retine";

interface Stop {
  /** A route of the app, or of its API stack: "Breathe", "API/Shapes". */
  screen: string;
  seconds: number;
  /** What the runner read in the system log when the previous launch died. */
  crash?: string;
}

const port = process.env.RETINE_TOUR_PORT;
const wait = (ms: number) => new Promise((resolve) => setTimeout(resolve, ms));

/** Seconds a screen gets to load before its canvases are first read. */
const SETTLE = 2;

const readCanvases = () =>
  retine ? observedCanvases(retine).map((canvas) => canvas.read()) : [];

/** Opens the screen monitoring/tour.mjs asks for, then reports and says so. */
const visit = async () => {
  const url = `http://localhost:${port}`;
  const stop: Stop = await (await fetch(`${url}/next`)).json();
  if (stop.crash) {
    retine?.captureError(stop.crash, { source: "system log" });
  }
  if (!stop.screen) {
    await retine?.flush();
    await fetch(`${url}/done`);
    return;
  }
  const [name, screen] = stop.screen.split("/");
  const { navigate } = navigationRef as unknown as {
    navigate: (name: string, params?: { screen: string }) => void;
  };
  navigate(name, screen ? { screen } : undefined);
  await wait(SETTLE * 1000);
  const before = readCanvases();
  await wait(Math.max(0, stop.seconds - SETTLE) * 1000);
  const after = readCanvases();
  reportGPUErrors();
  // Leaving the screen unmounts its canvases, which sends their totals.
  navigationRef.resetRoot({ index: 0, routes: [{ name: "Home" }] });
  await wait(1000);
  await retine?.flush();
  await fetch(`${url}/done`, {
    method: "POST",
    body: JSON.stringify({ before, after, errors: Skia.getGPUErrors() }),
  });
};

export const useTour = () => {
  useEffect(() => {
    if (port) {
      visit().catch((e) => console.error("tour", e));
    }
  }, []);
};

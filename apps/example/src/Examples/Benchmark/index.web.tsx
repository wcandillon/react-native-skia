// The benchmark on the web: one scene per page load, picked by the URL
// (/benchmark?scene=shapes), rotating as on native. benchmarks/web.mjs opens
// it in Chrome and measures the frames and the main thread.
import React, { useEffect } from "react";
import {
  Easing,
  useSharedValue,
  withRepeat,
  withTiming,
} from "react-native-reanimated";
import { Canvas } from "react-native-skia";

import type { Scene } from "./plan";
import { SCENES } from "./plan";
import { BenchScene, H, W } from "./scenes";

declare global {
  interface Window {
    // Frame timestamps from requestAnimationFrame, for the runner.
    __benchFrames: number[];
    __benchScene: Scene;
  }
}

const sceneFromUrl = (): Scene => {
  const scene = new URLSearchParams(window.location.search).get("scene");
  return SCENES.includes(scene as Scene) ? (scene as Scene) : "shapes";
};

export const Benchmark = () => {
  const scene = sceneFromUrl();
  const t = useSharedValue(0);
  useEffect(() => {
    window.__benchScene = scene;
    window.__benchFrames = [];
    let id = requestAnimationFrame(function tick(now) {
      window.__benchFrames.push(now);
      id = requestAnimationFrame(tick);
    });
    t.value = withRepeat(
      withTiming(Math.PI * 2, { duration: 4000, easing: Easing.linear }),
      -1,
      false
    );
    return () => cancelAnimationFrame(id);
  }, [scene, t]);
  return (
    <Canvas style={{ width: W, height: H }}>
      <BenchScene scene={scene} t={t} />
    </Canvas>
  );
};

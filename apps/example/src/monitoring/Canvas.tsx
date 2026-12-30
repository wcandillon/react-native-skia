import { NavigationRouteContext } from "@react-navigation/native";
import { observeCanvas } from "@retine/react-native";
import React, {
  useContext,
  useImperativeHandle,
  useLayoutEffect,
  useRef,
} from "react";
import type { CanvasProps, CanvasRef, CanvasStats } from "react-native-skia";
import { Canvas as SkiaCanvas } from "react-native-skia";

import { retine } from "./retine";

const INTERVAL = 1000;

/**
 * Samples the time between two frames, averaged over each second. The first
 * and the last second of an animation are only partly animated: a second
 * counts when the canvas also presented in the one before and the one after.
 */
const sampleFrames = (read: () => CanvasStats | undefined, label: string) => {
  let last = read();
  let previous = 0;
  let candidate: number | null = null;
  const timer = setInterval(() => {
    const stats = read();
    if (!stats) {
      return;
    }
    const presented = last ? stats.frames.presented - last.frames.presented : 0;
    const elapsed = last ? stats.timestamp - last.timestamp : 0;
    if (presented > 0 && candidate !== null) {
      retine?.recordTiming("frameMs", candidate, { label });
    }
    candidate = presented > 0 && previous > 0 ? elapsed / presented : null;
    previous = presented;
    last = stats;
  }, INTERVAL);
  return () => clearInterval(timer);
};

const ObservedCanvas = ({ ref, ...props }: CanvasProps) => {
  const canvas = useRef<CanvasRef>(null);
  const label = useContext(NavigationRouteContext)?.name ?? "unknown";
  useImperativeHandle(ref, () => canvas.current!, []);
  useLayoutEffect(() => {
    if (!retine) {
      return undefined;
    }
    const stopObserving = observeCanvas(retine, canvas, { label });
    const stopSampling = sampleFrames(() => canvas.current?.getStats(), label);
    return () => {
      stopSampling();
      stopObserving();
    };
  }, [label]);
  return <SkiaCanvas ref={canvas} {...props} />;
};

/** The Canvas of React Native Skia, reported under the name of its screen. */
export const Canvas = retine ? ObservedCanvas : SkiaCanvas;

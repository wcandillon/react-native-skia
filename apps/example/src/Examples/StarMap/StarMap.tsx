import type { RefObject } from "react";
import React, { useEffect, useLayoutEffect, useRef, useState } from "react";
import type { GestureResponderEvent } from "react-native";
import { StyleSheet, Text, useWindowDimensions, View } from "react-native";
import type { SkPoint } from "react-native-skia";
import {
  Canvas,
  Circle,
  Fill,
  Group,
  RadialGradient,
  vec,
} from "react-native-skia";

import { DUST, STARS } from "./stars";

const REACH = 60;
const HOLE = 24;

interface GalaxyProps {
  finger: SkPoint;
  width: number;
  height: number;
}

// Plain React on purpose: no shared value and no memo. Every star is rendered
// again on every frame, with props made on the spot, although only the ones
// around the finger change.
const Galaxy = ({ finger, width, height }: GalaxyProps) =>
  STARS.map((star, i) => {
    const x = width / 2 + star.x * width;
    const y = height / 2 + star.y * width;
    const dx = x - finger.x;
    const dy = y - finger.y;
    const distance = Math.hypot(dx, dy) || 1;
    const pull = Math.max(0, 1 - distance / REACH);
    const push = (pull * pull * 60) / distance;
    return (
      <Circle
        key={i}
        r={star.r * (1 + pull)}
        color={star.color}
        opacity={star.opacity + (1 - star.opacity) * pull}
        transform={[
          // Exactly x and y out of reach: a rounding error is a change too.
          { translateX: x + dx * push },
          { translateY: y + dy * push },
        ]}
      />
    );
  });

// Made once, around the origin and one unit wide: React skips it from then on.
const DUST_ELEMENTS = DUST.map(({ x, y, r, color, opacity }, i) => (
  <Circle key={i} cx={x} cy={y} r={r / 400} color={color} opacity={opacity} />
));

const Sky = ({ width, height }: Omit<GalaxyProps, "finger">) => (
  <>
    <Fill color="#05060f" />
    <Fill>
      <RadialGradient
        c={vec(width / 2, height / 2)}
        r={width * 0.75}
        colors={["#6b4a5acc", "#2a2350aa", "#0b0d2400"]}
        positions={[0, 0.35, 1]}
      />
    </Fill>
    <Group
      transform={[
        { translateX: width / 2 },
        { translateY: height / 2 },
        { scale: width },
      ]}
    >
      {DUST_ELEMENTS}
    </Group>
  </>
);

const BlackHole = ({ finger }: Pick<GalaxyProps, "finger">) => (
  <>
    <Circle c={finger} r={HOLE * 2.4}>
      <RadialGradient
        c={finger}
        r={HOLE * 2.4}
        colors={["#ff9a3c00", "#ffb45ccc", "#ff6a3d55", "#ff6a3d00"]}
        positions={[0.36, 0.44, 0.62, 1]}
      />
    </Circle>
    <Circle c={finger} r={HOLE} color="black" />
    <Circle
      c={finger}
      r={HOLE}
      color="#fff1d6"
      style="stroke"
      strokeWidth={1.5}
    />
  </>
);

// Where the black hole is on this frame: under the finger, or on a slow orbit
// while nothing touches the screen.
const useFinger = (width: number, height: number) => {
  const touch = useRef<SkPoint | null>(null);
  const [finger, setFinger] = useState<SkPoint>({
    x: width / 2,
    y: height / 2,
  });
  useEffect(() => {
    const start = performance.now();
    let last = start;
    const tick = (now: number) => {
      const elapsed = now - last;
      last = now;
      const t = (now - start) / 1000;
      const orbit = {
        x: width / 2 + Math.sin(t * 1.1) * width * 0.34,
        y: height / 2 + Math.sin(t * 0.7 + 1) * width * 0.5,
      };
      // Under the finger at once, back to the orbit smoothly.
      const catchUp = 1 - Math.exp(-elapsed / 180);
      const down = touch.current;
      setFinger(
        (from) =>
          down ?? {
            x: from.x + (orbit.x - from.x) * catchUp,
            y: from.y + (orbit.y - from.y) * catchUp,
          }
      );
      frame = requestAnimationFrame(tick);
    };
    let frame = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(frame);
  }, [width, height]);
  const move = ({ nativeEvent }: GestureResponderEvent) => {
    touch.current = { x: nativeEvent.pageX, y: nativeEvent.pageY };
  };
  const release = () => {
    touch.current = null;
  };
  return {
    finger,
    handlers: {
      onTouchStart: move,
      onTouchMove: move,
      onTouchEnd: release,
      onTouchCancel: release,
    },
  };
};

const total = (STARS.length + DUST.length).toLocaleString("en");
const rendered = STARS.length.toLocaleString("en");

// Counts the renders React commits, which is one per frame.
const FrameCounter = ({ renders }: { renders: RefObject<number> }) => {
  const [fps, setFps] = useState(0);
  useEffect(() => {
    let count = renders.current;
    let since = performance.now();
    const interval = setInterval(() => {
      const now = performance.now();
      setFps(Math.round(((renders.current - count) * 1000) / (now - since)));
      count = renders.current;
      since = now;
    }, 500);
    return () => clearInterval(interval);
  }, [renders]);
  return (
    <View style={styles.counter} pointerEvents="none">
      <Text style={styles.fps}>{fps}</Text>
      <Text style={styles.label}>
        {`renders per second\n${total} stars, ${rendered} of them rendered on every frame`}
      </Text>
    </View>
  );
};

export const StarMap = () => {
  const { width, height } = useWindowDimensions();
  const { finger, handlers } = useFinger(width, height);
  const renders = useRef(0);
  useLayoutEffect(() => {
    renders.current++;
  }, [finger]);
  return (
    <View style={styles.container} {...handlers}>
      <Canvas style={styles.container} testID="star-map-canvas">
        <Sky width={width} height={height} />
        <Galaxy finger={finger} width={width} height={height} />
        <BlackHole finger={finger} />
      </Canvas>
      <FrameCounter renders={renders} />
    </View>
  );
};

const styles = StyleSheet.create({
  container: {
    flex: 1,
    backgroundColor: "#05060f",
  },
  counter: {
    position: "absolute",
    left: 24,
    bottom: 72,
  },
  fps: {
    color: "white",
    fontSize: 72,
    lineHeight: 76,
    fontWeight: "700",
    fontVariant: ["tabular-nums"],
  },
  label: {
    color: "#ffffffb0",
    fontSize: 15,
    lineHeight: 21,
  },
});

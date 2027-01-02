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
  Text as SkiaText,
  useFont,
  vec,
} from "react-native-skia";

import { DUST, STARS } from "./stars";

const FONT = require("../../assets/SF-Mono-Semibold.otf");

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

interface Spark {
  id: number;
  x: number;
  y: number;
  angle: number;
  speed: number;
  born: number;
}

const SPARK_LIFE = 700;
const SPARK_EVERY = 24;

// Each spark is a component that mounts, moves, and unmounts.
const Sparks = ({ sparks, now }: { sparks: Spark[]; now: number }) =>
  sparks.map(({ id, x, y, angle, speed, born }) => {
    const age = (now - born) / SPARK_LIFE;
    const distance = HOLE + speed * (1 - (1 - age) ** 2);
    return (
      <Circle
        key={id}
        cx={x + Math.cos(angle + age) * distance}
        cy={y + Math.sin(angle + age) * distance}
        r={2.4 * (1 - age)}
        color={id % 3 === 0 ? "#fff1d6" : "#ffab57"}
      />
    );
  });

interface Frame {
  commit: number;
  now: number;
  finger: SkPoint;
  sparks: Spark[];
}

const nextFrame = (from: Frame, now: number, finger: SkPoint): Frame => {
  const sparks = from.sparks.filter(({ born }) => now - born < SPARK_LIFE);
  // By the clock, so that a slow phone draws the same scene as a fast one.
  const first = Math.floor(from.now / SPARK_EVERY) + 1;
  const last = Math.floor(now / SPARK_EVERY);
  for (let id = Math.max(first, last - 8); id <= last; id++) {
    sparks.push({
      ...finger,
      id,
      angle: id * 2.4,
      speed: 40 + ((id * 37) % 60),
      born: now,
    });
  }
  return { commit: from.commit + 1, now, finger, sparks };
};

// The state of the scene. The black hole is under the finger, or on a slow
// orbit while nothing touches the screen.
const useFrame = (width: number, height: number) => {
  const touch = useRef<SkPoint | null>(null);
  const [state, setState] = useState<Frame>({
    commit: 0,
    now: 0,
    finger: { x: width / 2, y: height / 2 },
    sparks: [],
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
      setState((from) =>
        nextFrame(
          from,
          now - start,
          down ?? {
            x: from.finger.x + (orbit.x - from.finger.x) * catchUp,
            y: from.finger.y + (orbit.y - from.finger.y) * catchUp,
          }
        )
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
    state,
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

// Drawn with the scene: a frame shows the number of the commit it comes from.
const CommitNumber = ({
  commit,
  height,
}: {
  commit: number;
  height: number;
}) => {
  const font = useFont(FONT, 56);
  return (
    <SkiaText
      x={24}
      y={height - 150}
      font={font}
      color="white"
      text={`#${commit.toLocaleString("en")}`}
    />
  );
};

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
      <Text style={styles.fps}>{`${fps} React commits per second`}</Text>
      <Text style={styles.label}>
        {`${total} stars, ${rendered} of them rendered on every commit`}
      </Text>
    </View>
  );
};

export const StarMap = () => {
  const { width, height } = useWindowDimensions();
  const { state, handlers } = useFrame(width, height);
  const { finger, commit } = state;
  const renders = useRef(0);
  useLayoutEffect(() => {
    renders.current++;
  }, [commit]);
  return (
    <View style={styles.container} {...handlers}>
      <Canvas style={styles.container} testID="star-map-canvas">
        <Sky width={width} height={height} />
        <Galaxy finger={finger} width={width} height={height} />
        <Sparks sparks={state.sparks} now={state.now} />
        <BlackHole finger={finger} />
        <CommitNumber commit={commit} height={height} />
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
    fontSize: 20,
    lineHeight: 28,
    fontWeight: "700",
    fontVariant: ["tabular-nums"],
  },
  label: {
    color: "#ffffffb0",
    fontSize: 15,
    lineHeight: 21,
  },
});

import React, {
  useCallback,
  useEffect,
  useLayoutEffect,
  useMemo,
  useRef,
  useState,
} from "react";
import {
  Keyboard,
  Platform,
  Pressable,
  StyleSheet,
  Text,
  TextInput,
  View,
  useWindowDimensions,
} from "react-native";
import { useNavigation } from "@react-navigation/native";
import { useSafeAreaInsets } from "react-native-safe-area-context";
import type { SharedValue } from "react-native-reanimated";
import Animated, {
  Easing,
  useDerivedValue,
  useSharedValue,
  withDelay,
  withTiming,
} from "react-native-reanimated";
import type {
  SkFont,
  SkRuntimeEffect,
  SkTypefaceFontProvider,
} from "react-native-skia";
import {
  Canvas,
  Fill,
  Group,
  LinearGradient,
  Paint,
  Paragraph,
  Rect,
  Shader,
  Skia,
  Text as SkiaText,
  TileMode,
  matchFont,
  rect,
  rrect,
  useClock,
  useFont,
  useFonts,
  vec,
} from "react-native-skia";

import type { Scene, SceneLine, SceneNote } from "./scene";
import {
  countRows,
  editScene,
  emptyScene,
  finalScene,
  nextScene,
  toCode,
} from "./scene";
import { tutorials } from "./tutorials";
import type { Theme } from "./themes";
import { themes } from "./themes";

// Geist Mono Highlight (https://geist-mono-highlight.vercel.app) is a COLRv1
// color font that highlights code by itself: its contextual alternates pick
// the colored glyphs while the text is being shaped. This is why it needs the
// Paragraph API: the Text component doesn't shape the text.
//
// The original font has a light and a dark palette, and there is no API to
// select one: Core Text follows the appearance of the system, FreeType uses
// the first one. In our copy of the font, both entries of the CPAL table
// (colorRecordIndices) point to the dark palette.

const PADDING = 20;
const COLUMNS = 45;
// Advance of the glyphs of Geist Mono, in em
const ADVANCE = 0.6;
const LINE_HEIGHT = 1.5;
// The code doesn't wrap
const MAX_LINE_WIDTH = 10000;
const TABS_HEIGHT = 48;
const FOOTER_HEIGHT = 56;

const UNIFORMS: Record<string, number> = { size: 2, time: 1 };

const sleep = (ms: number) =>
  new Promise<void>((resolve) => setTimeout(resolve, ms));

const compile = (code: string) => {
  const effect = Skia.RuntimeEffect.Make(code);
  for (let i = 0; i < effect.getUniformCount(); i++) {
    const name = effect.getUniformName(i);
    const { columns, rows, isInteger } = effect.getUniform(i);
    if (isInteger || columns * rows !== UNIFORMS[name]) {
      throw new Error(`unknown uniform '${name}'`);
    }
  }
  return effect;
};

// Goes from 0 to 1 when the component mounts
const useReveal = (duration: number) => {
  const progress = useSharedValue(0);
  useEffect(() => {
    progress.value = withTiming(1, {
      duration,
      easing: Easing.inOut(Easing.cubic),
    });
  }, [duration, progress]);
  return progress;
};

// A circle that grows from (x, y) until it covers the canvas
const useCircle = (
  progress: SharedValue<number>,
  x: number,
  y: number,
  maxRadius: number
) =>
  useDerivedValue(() => {
    const r = progress.value * maxRadius;
    return rrect(rect(x - r, y - r, 2 * r, 2 * r), r, r);
  });

interface Preview {
  effect: SkRuntimeEffect;
  // The first step of a tutorial bursts in, the next ones fade in
  burst: boolean;
}

interface ShaderLayerProps extends Preview {
  clock: SharedValue<number>;
  width: number;
  height: number;
}

const ShaderLayer = ({
  effect,
  burst,
  clock,
  width,
  height,
}: ShaderLayerProps) => {
  const progress = useReveal(burst ? 1100 : 700);
  const clip = useCircle(
    progress,
    width / 2,
    height / 2,
    Math.hypot(width, height) / 2
  );
  const uniforms = useDerivedValue(() => ({
    size: [width, height],
    time: clock.value / 1000,
  }));
  return (
    <Group
      clip={burst ? clip : undefined}
      opacity={burst ? undefined : progress}
    >
      <Fill>
        <Shader source={effect} uniforms={uniforms} />
      </Fill>
    </Group>
  );
};

// Turns what is drawn into light
const glow = (() => {
  const paint = Skia.Paint();
  paint.setImageFilter(
    Skia.ImageFilter.MakeColorFilter(
      Skia.ColorFilter.MakeMatrix([
        1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0.8, 0,
      ]),
      Skia.ImageFilter.MakeBlur(7, 7, TileMode.Decal, null)
    )
  );
  return paint;
})();
// How far the light goes
const GLOW_RADIUS = 24;

const NOTE_FONT_SIZE = 16;

// The font of the system, except on the Web, which doesn't have any: there,
// matchFont throws
const useNoteFont = () => {
  const isWeb = Platform.OS === "web";
  const webFont = useFont(
    isWeb ? require("../Roboto-Regular.otf") : null,
    NOTE_FONT_SIZE
  );
  const systemFont = useMemo(
    () =>
      isWeb
        ? null
        : matchFont({
            fontFamily: Platform.select({
              ios: "System",
              macos: "System",
              default: "sans-serif",
            }),
            fontSize: NOTE_FONT_SIZE,
          }),
    [isWeb]
  );
  return isWeb ? webFont : systemFont;
};

// Each line is a paragraph of its own. The rules of the font look far ahead
// and far behind: in a single paragraph, adding a line can change the colors
// of the other ones.
const useCode = (
  text: string,
  theme: Theme,
  fontMgr: SkTypefaceFontProvider,
  fontSize: number
) =>
  useMemo(() => {
    const result = Skia.ParagraphBuilder.Make({}, fontMgr)
      .pushStyle({
        color: Skia.Color(theme.text),
        fontFamilies: ["GeistMonoHighlight"],
        fontSize,
        heightMultiplier: LINE_HEIGHT,
        halfLeading: true,
        fontVariations: [
          { axis: "THME", value: theme.axis },
          { axis: "DPTH", value: 100 },
        ],
        fontFeatures: [{ name: "kern", value: 0 }],
      })
      .addText(text)
      .build();
    result.layout(MAX_LINE_WIDTH);
    return result;
  }, [text, theme, fontMgr, fontSize]);

interface CodeLineProps extends SceneLine {
  // Skips the fade in
  settled: boolean;
  theme: Theme;
  fontMgr: SkTypefaceFontProvider;
  fontSize: number;
  top: number;
}

const CodeLine = ({
  text,
  row,
  lit,
  leaving,
  delay,
  settled,
  theme,
  fontMgr,
  fontSize,
  top,
}: CodeLineProps) => {
  const { width } = useWindowDimensions();
  const height = fontSize * LINE_HEIGHT;
  const targetY = top + row * height;
  const visibleOpacity = lit ? 1 : 0.35;
  const targetOpacity = leaving ? 0 : visibleOpacity;
  const y = useSharedValue(targetY);
  const opacity = useSharedValue(settled ? targetOpacity : 0);
  useEffect(() => {
    y.value = withTiming(targetY, {
      duration: 600,
      easing: Easing.inOut(Easing.cubic),
    });
  }, [targetY, y]);
  useEffect(() => {
    opacity.value = withDelay(
      delay,
      withTiming(targetOpacity, { duration: leaving ? 250 : 600 })
    );
  }, [delay, leaving, opacity, targetOpacity]);
  const transform = useDerivedValue(() => [{ translateY: y.value }]);
  const paragraph = useCode(text, theme, fontMgr, fontSize);
  // The clip keeps the layer that fades the line small
  return (
    <Group transform={transform} clip={rect(0, 0, width, height)}>
      <Group layer={<Paint opacity={opacity} />}>
        <Paragraph
          paragraph={paragraph}
          x={PADDING}
          y={0}
          width={MAX_LINE_WIDTH}
        />
      </Group>
    </Group>
  );
};

interface CodeNoteProps extends SceneNote {
  settled: boolean;
  theme: Theme;
  font: SkFont;
  fontMgr: SkTypefaceFontProvider;
  fontSize: number;
  top: number;
}

// Lights up a part of the code, underlines it, and says something about it
const CodeNote = ({
  text,
  code,
  row,
  column,
  length,
  leaving,
  delay,
  settled,
  theme,
  font,
  fontMgr,
  fontSize,
  top,
}: CodeNoteProps) => {
  const progress = useSharedValue(settled && !leaving ? 1 : 0);
  useEffect(() => {
    progress.value = leaving
      ? withTiming(0, { duration: 250 })
      : withDelay(
          delay,
          withTiming(1, { duration: 800, easing: Easing.out(Easing.cubic) })
        );
  }, [delay, leaving, progress]);
  const { width } = useWindowDimensions();
  const paragraph = useCode(code, theme, fontMgr, fontSize);
  const lineHeight = fontSize * LINE_HEIGHT;
  const x = PADDING + column * fontSize * ADVANCE;
  const y = top + (row + 1) * lineHeight;
  const codeWidth = length * fontSize * ADVANCE;
  const labelX = Math.min(x, width - PADDING - font.measureText(text).width);
  const underline = useDerivedValue(() => progress.value * codeWidth);
  const labelY = useDerivedValue(() => y + 24 + (1 - progress.value) * 6);
  return (
    <>
      <Group
        clip={rect(
          x - GLOW_RADIUS,
          y - lineHeight - GLOW_RADIUS,
          codeWidth + 2 * GLOW_RADIUS,
          lineHeight + 2 * GLOW_RADIUS
        )}
      >
        <Group layer={<Paint opacity={progress} />}>
          <Group layer={glow}>
            <Group clip={rect(x, y - lineHeight, codeWidth, lineHeight)}>
              <Paragraph
                paragraph={paragraph}
                x={PADDING}
                y={y - lineHeight}
                width={MAX_LINE_WIDTH}
              />
            </Group>
          </Group>
        </Group>
      </Group>
      <Group opacity={progress}>
        <Rect
          x={x}
          y={y + 2}
          width={underline}
          height={1}
          color={theme.accent}
          opacity={0.7}
        />
        <SkiaText
          text={text}
          font={font}
          x={labelX}
          y={labelY}
          color={theme.text}
        />
      </Group>
    </>
  );
};

interface CodeLayerProps {
  theme: Theme;
  scene: Scene;
  fontMgr: SkTypefaceFontProvider;
  noteFont: SkFont;
  fontSize: number;
  y: number;
}

const CodeLayer = ({
  theme,
  scene,
  fontMgr,
  noteFont,
  fontSize,
  y,
}: CodeLayerProps) => {
  const { width, height } = useWindowDimensions();
  const progress = useReveal(900);
  const clip = useCircle(
    progress,
    width / 2,
    height,
    Math.hypot(width, height)
  );
  // A theme that comes in shows what is already there without animating it
  const [settled] = useState(
    () => new Set([...scene.lines, ...scene.notes].map(({ id }) => id))
  );
  return (
    <Group clip={clip}>
      <Fill color={theme.background} />
      {scene.notes.map((note) => (
        <CodeNote
          key={note.id}
          {...note}
          settled={settled.has(note.id)}
          theme={theme}
          font={noteFont}
          fontMgr={fontMgr}
          fontSize={fontSize}
          top={y}
        />
      ))}
      {scene.lines.map((line) => (
        <CodeLine
          key={line.id}
          {...line}
          settled={settled.has(line.id)}
          theme={theme}
          fontMgr={fontMgr}
          fontSize={fontSize}
          top={y}
        />
      ))}
    </Group>
  );
};

// The layer being revealed goes on top of the one it replaces
interface Layer<T> {
  id: number;
  value: T;
}

const pushLayer =
  <T,>(value: T) =>
  (layers: Layer<T>[]): Layer<T>[] => {
    const last = layers[layers.length - 1];
    return [...layers.slice(-1), { id: last ? last.id + 1 : 0, value }];
  };

export const ColorFont = () => {
  const { width, height } = useWindowDimensions();
  const insets = useSafeAreaInsets();
  const navigation = useNavigation();
  const clock = useClock();
  const fontMgr = useFonts({
    GeistMonoHighlight: [require("./GeistMonoHighlight.ttf")],
  });

  const noteFont = useNoteFont();

  const [tutorial, setTutorial] = useState({ index: 0, id: 0 });
  const [step, setStep] = useState(0);
  const [scene, setScene] = useState(emptyScene);
  const [playing, setPlaying] = useState(true);
  const [editing, setEditing] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [effects, setEffects] = useState<Layer<Preview>[]>([]);
  const [themeLayers, setThemeLayers] = useState<Layer<Theme>[]>([
    { id: 0, value: themes[0] },
  ]);
  const theme = themeLayers[themeLayers.length - 1].value;
  // What the next step starts from
  const currentScene = useRef(emptyScene);
  // Goes from one tutorial to the next until the screen is touched
  const autoplay = useRef(true);

  // Let the shader go edge to edge
  useLayoutEffect(() => {
    const parent = navigation.getParent();
    parent?.setOptions({ headerShown: false });
    return () => parent?.setOptions({ headerShown: true });
  }, [navigation]);

  useEffect(() => {
    const show = Keyboard.addListener("keyboardDidShow", () =>
      setEditing(true)
    );
    const hide = Keyboard.addListener("keyboardDidHide", () =>
      setEditing(false)
    );
    return () => {
      show.remove();
      hide.remove();
    };
  }, []);

  const run = useCallback((source: string, burst = false) => {
    try {
      const effect = compile(source);
      setEffects(pushLayer({ effect, burst }));
      setError(null);
    } catch (e) {
      const message = e instanceof Error ? e.message : String(e);
      setError(message.trim().split("\n")[0]);
    }
  }, []);

  const show = useCallback((value: Scene) => {
    currentScene.current = value;
    setScene(value);
  }, []);

  const nextTheme = useCallback(() => {
    setThemeLayers((layers) => {
      const current = themes.indexOf(layers[layers.length - 1].value);
      return pushLayer(themes[(current + 1) % themes.length])(layers);
    });
  }, []);

  const ready = fontMgr !== null && noteFont !== null;
  useEffect(() => {
    if (!ready) {
      return;
    }
    let cancelled = false;
    const play = async () => {
      const { steps } = tutorials[tutorial.index];
      setError(null);
      setPlaying(true);
      for (let i = 0; i < steps.length; i++) {
        const next = nextScene(currentScene.current, steps[i]);
        setStep(i);
        show(next.scene);
        await sleep(next.linesReady);
        if (cancelled) {
          return;
        }
        run(steps[i].code, i === 0);
        await sleep(next.duration - next.linesReady);
        if (cancelled) {
          return;
        }
      }
      // Step back, and look at the whole program
      show(finalScene(currentScene.current));
      setPlaying(false);
      const nextTutorial = () =>
        setTutorial(({ index, id }) => ({
          index: (index + 1) % tutorials.length,
          id: id + 1,
        }));
      for (const action of [nextTheme, nextTutorial]) {
        await sleep(2200);
        if (cancelled || !autoplay.current) {
          return;
        }
        action();
      }
    };
    play();
    return () => {
      cancelled = true;
    };
  }, [ready, tutorial, run, show, nextTheme]);

  const fontSize = (width - 2 * PADDING) / COLUMNS / ADVANCE;
  const lineHeight = fontSize * LINE_HEIGHT;
  // The preview takes what the longest sample leaves, and makes room for the
  // keyboard while the code is being edited.
  const maxRows = Math.max(
    ...tutorials.flatMap(({ steps }) => steps.map(countRows))
  );
  const footerHeight = FOOTER_HEIGHT + insets.bottom;
  const previewHeight = editing
    ? insets.top + 80
    : Math.max(
        insets.top + 80,
        // A whole number, so that the edge of the preview is sharp
        Math.round(height - maxRows * lineHeight - TABS_HEIGHT - footerHeight)
      );
  const codeY = previewHeight + TABS_HEIGHT;

  return (
    <View style={[styles.container, { backgroundColor: theme.background }]}>
      <Canvas style={StyleSheet.absoluteFill}>
        {fontMgr &&
          noteFont &&
          themeLayers.map(({ id, value }) => (
            <CodeLayer
              key={id}
              theme={value}
              scene={scene}
              fontMgr={fontMgr}
              noteFont={noteFont}
              fontSize={fontSize}
              y={codeY}
            />
          ))}
        <Group layer clip={rect(0, 0, width, previewHeight)}>
          {effects.map(({ id, value }) => (
            <ShaderLayer
              key={id}
              {...value}
              clock={clock}
              width={width}
              height={previewHeight}
            />
          ))}
          <Rect
            x={0}
            y={0}
            width={width}
            height={previewHeight}
            blendMode="dstIn"
          >
            <LinearGradient
              start={vec(0, previewHeight * 0.7)}
              end={vec(0, previewHeight - 2)}
              colors={["black", "transparent"]}
            />
          </Rect>
        </Group>
      </Canvas>
      <View style={[styles.tabs, { top: previewHeight }]}>
        {tutorials.map(({ name, steps }, index) => {
          const selected = index === tutorial.index;
          const progress = selected ? (step + 1) / steps.length : 0;
          return (
            <Pressable
              key={name}
              hitSlop={8}
              onPress={() => {
                autoplay.current = false;
                Keyboard.dismiss();
                setTutorial(({ id }) => ({ index, id: id + 1 }));
              }}
            >
              <Text
                style={[
                  styles.tab,
                  { color: theme.text, opacity: selected ? 1 : 0.45 },
                ]}
              >
                {name}.sksl
              </Text>
              <Animated.View
                style={[
                  styles.progress,
                  {
                    backgroundColor: theme.accent,
                    width: `${progress * 100}%`,
                    transitionProperty: "width",
                    transitionDuration: 500,
                  },
                ]}
              />
            </Pressable>
          );
        })}
      </View>
      {/* Provides the caret and the selection, the canvas draws the text */}
      <TextInput
        style={[
          styles.input,
          {
            top: codeY,
            bottom: footerHeight,
            fontSize,
            lineHeight,
          },
        ]}
        value={toCode(scene)}
        editable={!playing}
        onFocus={() => {
          autoplay.current = false;
        }}
        onChangeText={(value) => {
          show(editScene(currentScene.current, value));
          run(value);
        }}
        selectionColor={theme.accent}
        multiline
        autoCapitalize="none"
        autoCorrect={false}
        spellCheck={false}
        keyboardType="ascii-capable"
        keyboardAppearance="dark"
      />
      <View
        style={[
          styles.footer,
          { height: footerHeight, paddingBottom: insets.bottom },
        ]}
      >
        {error && (
          <Text style={styles.error} numberOfLines={2}>
            {error}
          </Text>
        )}
        {themes.map((item) => (
          <Pressable
            key={item.name}
            accessibilityRole="button"
            accessibilityLabel={item.name}
            hitSlop={6}
            onPress={() => {
              autoplay.current = false;
              if (item !== theme) {
                setThemeLayers(pushLayer(item));
              }
            }}
            style={[
              styles.swatch,
              { borderColor: item === theme ? theme.text : "transparent" },
            ]}
          >
            <View style={[styles.dot, { backgroundColor: item.accent }]} />
          </Pressable>
        ))}
      </View>
    </View>
  );
};

const mono = Platform.select({ ios: "Menlo", default: "monospace" });

const styles = StyleSheet.create({
  container: {
    flex: 1,
  },
  tabs: {
    position: "absolute",
    left: PADDING,
    right: PADDING,
    height: TABS_HEIGHT,
    flexDirection: "row",
    gap: 20,
  },
  tab: {
    fontFamily: mono,
    fontSize: 13,
    paddingVertical: 6,
  },
  progress: {
    height: 2,
    borderRadius: 1,
  },
  input: {
    position: "absolute",
    left: PADDING,
    right: 0,
    padding: 0,
    paddingTop: 0,
    color: "transparent",
    fontFamily: mono,
    textAlignVertical: "top",
  },
  footer: {
    position: "absolute",
    left: PADDING,
    right: PADDING,
    bottom: 0,
    flexDirection: "row",
    alignItems: "center",
    justifyContent: "center",
    gap: 4,
  },
  error: {
    flex: 1,
    color: "#ff6b6b",
    fontSize: 13,
  },
  swatch: {
    borderWidth: 2,
    borderRadius: 14,
    padding: 3,
  },
  dot: {
    width: 18,
    height: 18,
    borderRadius: 9,
  },
});

import React, { useMemo, useState } from "react";
import {
  Platform,
  Pressable,
  ScrollView,
  StyleSheet,
  Text,
  TextInput,
  View,
  useWindowDimensions,
} from "react-native";
import { Canvas, Paragraph, Skia, useFonts } from "react-native-skia";

// Geist Mono Highlight (https://geist-mono-highlight.vercel.app) is a COLRv1
// color font that highlights code by itself: its contextual alternates pick
// the colored glyphs while the text is being shaped. This is why it needs the
// Paragraph API: the Text component doesn't shape the text.

const PADDING = 16;
const FONT_SIZE = 14;

// The font has a light and a dark palette, and there is no API to select one.
// Core Text picks the dark palette, FreeType (Android and Web) the light one.
const isDark = Platform.OS === "ios" || Platform.OS === "macos";
const colors = isDark
  ? { background: "#0a0a0a", text: "#ededed", border: "#333333" }
  : { background: "#ffffff", text: "#171717", border: "#dddddd" };

const themes = [
  "Off",
  "Vercel",
  "Dracula",
  "One Dark",
  "Monokai",
  "Tokyo Night",
  "Mono",
];

const samples = {
  TypeScript: `async function getUser(id: string) {
  // Load a public profile
  const url = \`/users/\${id}\`;
  const res = await fetch(url);
  if (res.status === 404) {
    throw new Error("Not found");
  }
  return res.json();
}`,
  Rust: `fn main() {
    let sizes = vec![16, 24, 42];
    // Sum the even ones
    let total: i32 = sizes
        .iter()
        .filter(|n| *n % 2 == 0)
        .sum();
    println!("total: {}", total);
}`,
  Python: `def fib(n):
    # Yields the first n numbers
    a, b = 0, 1
    for _ in range(n):
        yield a
        a, b = b, a + b

print("fib", list(fib(10)))`,
  SQL: `-- Top customers this year
SELECT name, SUM(total) AS spent
FROM orders
WHERE status = 'paid'
  AND year = 2026
GROUP BY name
LIMIT 10;`,
};
const sampleNames = Object.keys(samples) as (keyof typeof samples)[];

interface ChipProps {
  label: string;
  selected: boolean;
  onPress: () => void;
}

const Chip = ({ label, selected, onPress }: ChipProps) => (
  <Pressable
    onPress={onPress}
    style={[styles.chip, selected && styles.selectedChip]}
  >
    <Text style={[styles.chipLabel, selected && styles.selectedChipLabel]}>
      {label}
    </Text>
  </Pressable>
);

export const ColorFont = () => {
  const { width } = useWindowDimensions();
  const [code, setCode] = useState(samples.TypeScript);
  const [theme, setTheme] = useState(1);
  const [depth, setDepth] = useState(true);
  const fontMgr = useFonts({
    GeistMonoHighlight: [require("./GeistMonoHighlight.ttf")],
  });
  const paragraph = useMemo(() => {
    if (fontMgr === null) {
      return null;
    }
    const result = Skia.ParagraphBuilder.Make({}, fontMgr)
      .pushStyle({
        // Used by the glyphs that have no color of their own
        color: Skia.Color(colors.text),
        fontFamilies: ["GeistMonoHighlight"],
        fontSize: FONT_SIZE,
        heightMultiplier: 1.6,
        fontVariations: [
          { axis: "THME", value: theme },
          { axis: "DPTH", value: depth ? 100 : 0 },
        ],
        // The kerning of this font lays out the lines by itself: it moves the
        // glyphs that follow a line break, on top of what Paragraph does.
        fontFeatures: [{ name: "kern", value: 0 }],
      })
      .addText(code)
      .build();
    result.layout(width - PADDING * 2);
    return result;
  }, [fontMgr, code, theme, depth, width]);

  return (
    <ScrollView style={styles.container} keyboardShouldPersistTaps="handled">
      <View style={styles.row}>
        {sampleNames.map((name) => (
          <Chip
            key={name}
            label={name}
            selected={code === samples[name]}
            onPress={() => setCode(samples[name])}
          />
        ))}
      </View>
      <Canvas
        style={{ width, height: (paragraph?.getHeight() ?? 0) + PADDING * 2 }}
      >
        <Paragraph
          paragraph={paragraph}
          x={PADDING}
          y={PADDING}
          width={width - PADDING * 2}
        />
      </Canvas>
      <View style={styles.row}>
        {themes.map((name, index) => (
          <Chip
            key={name}
            label={name}
            selected={theme === index}
            onPress={() => setTheme(index)}
          />
        ))}
      </View>
      <View style={styles.row}>
        <Chip
          label="Syntax depth"
          selected={depth}
          onPress={() => setDepth(!depth)}
        />
      </View>
      <TextInput
        style={styles.input}
        value={code}
        onChangeText={setCode}
        multiline
        autoCapitalize="none"
        autoCorrect={false}
        spellCheck={false}
        keyboardType="ascii-capable"
      />
    </ScrollView>
  );
};

const styles = StyleSheet.create({
  container: {
    flex: 1,
    backgroundColor: colors.background,
  },
  row: {
    flexDirection: "row",
    flexWrap: "wrap",
    gap: 8,
    paddingHorizontal: PADDING,
    paddingTop: PADDING,
  },
  chip: {
    borderWidth: 1,
    borderColor: colors.border,
    borderRadius: 16,
    paddingHorizontal: 12,
    paddingVertical: 6,
  },
  selectedChip: {
    backgroundColor: colors.text,
  },
  chipLabel: {
    color: colors.text,
  },
  selectedChipLabel: {
    color: colors.background,
  },
  input: {
    margin: PADDING,
    padding: 12,
    minHeight: 160,
    borderWidth: 1,
    borderColor: colors.border,
    borderRadius: 8,
    color: colors.text,
    fontFamily: Platform.select({ ios: "Menlo", default: "monospace" }),
    fontSize: 13,
    textAlignVertical: "top",
  },
});

import type { Step } from "./tutorials";

// Everything below is in milliseconds
const FADE_OUT = 300;
const LINE_STAGGER = 110;
const NOTE_STAGGER = 700;
const READING_TIME = 2300;

// Height of a note, relative to the height of a line of code
const NOTE_HEIGHT = 1.9;

export interface SceneLine {
  id: number;
  text: string;
  // Distance to the top, in lines
  row: number;
  // Whether the current step is about this line
  lit: boolean;
  leaving: boolean;
  delay: number;
}

export interface SceneNote {
  id: number;
  text: string;
  row: number;
  // The line of code, and the part of it the note is about
  code: string;
  column: number;
  length: number;
  leaving: boolean;
  delay: number;
}

export interface Scene {
  lines: SceneLine[];
  notes: SceneNote[];
}

export const emptyScene: Scene = { lines: [], notes: [] };

let nextId = 0;

const staying = <T extends { leaving: boolean }>(items: T[]) =>
  items.filter(({ leaving }) => !leaving);

export const toCode = ({ lines }: Scene) =>
  staying(lines)
    .map(({ text }) => text)
    .join("\n");

// For each line of b, the index of the same line in a, or -1 if it is new
const matchLines = (a: string[], b: string[]) => {
  // lengths[i][j]: longest common subsequence of a[i...] and b[j...]
  const lengths = Array.from({ length: a.length + 1 }, () =>
    new Array<number>(b.length + 1).fill(0)
  );
  for (let i = a.length - 1; i >= 0; i--) {
    for (let j = b.length - 1; j >= 0; j--) {
      lengths[i][j] =
        a[i] === b[j]
          ? lengths[i + 1][j + 1] + 1
          : Math.max(lengths[i + 1][j], lengths[i][j + 1]);
    }
  }
  const matches = new Array<number>(b.length).fill(-1);
  let i = 0;
  let j = 0;
  while (i < a.length && j < b.length) {
    if (a[i] === b[j]) {
      matches[j++] = i++;
    } else if (lengths[i + 1][j] >= lengths[i][j + 1]) {
      i++;
    } else {
      j++;
    }
  }
  return matches;
};

const locateNotes = ({ code, notes }: Step) => {
  const lines = code.split("\n");
  return notes.map(({ on, text }) => {
    const line = lines.findIndex((item) => item.includes(on));
    const source = lines[line];
    return {
      text,
      line,
      code: source,
      column: source.indexOf(on),
      length: on.length,
    };
  });
};

export const countRows = (step: Step) =>
  step.code.split("\n").length +
  new Set(locateNotes(step).map(({ line }) => line)).size * NOTE_HEIGHT;

/**
 * The lines that go away fade out where they are, the ones that stay move to
 * their new position, then the new ones fade in, followed by the notes.
 */
export const nextScene = (scene: Scene, step: Step) => {
  const previous = staying(scene.lines);
  const texts = step.code.split("\n");
  const matches = matchLines(
    previous.map(({ text }) => text),
    texts
  );
  const located = locateNotes(step);
  const rows: number[] = [];
  let row = 0;
  let entering = 0;
  const lines = texts.map((text, index): SceneLine => {
    const match = matches[index];
    const noted = located.some(({ line }) => line === index);
    const line = {
      id: match === -1 ? nextId++ : previous[match].id,
      text,
      row,
      lit: match === -1 || noted,
      leaving: false,
      delay: match === -1 ? FADE_OUT + entering++ * LINE_STAGGER : 0,
    };
    rows.push(row);
    row += noted ? 1 + NOTE_HEIGHT : 1;
    return line;
  });
  const linesReady = FADE_OUT + entering * LINE_STAGGER;
  const notes = located.map(({ line, ...note }, index): SceneNote => ({
    ...note,
    id: nextId++,
    row: rows[line],
    leaving: false,
    delay: linesReady + 400 + index * NOTE_STAGGER,
  }));
  return {
    scene: {
      lines: [
        ...previous
          .filter((_, index) => !matches.includes(index))
          .map((line) => ({ ...line, leaving: true, delay: 0 })),
        ...lines,
      ],
      notes: [
        ...staying(scene.notes).map((note) => ({ ...note, leaving: true })),
        ...notes,
      ],
    },
    linesReady,
    duration: linesReady + 400 + notes.length * NOTE_STAGGER + READING_TIME,
  };
};

// The whole program, without the notes
export const finalScene = ({ lines, notes }: Scene): Scene => ({
  lines: staying(lines).map((line, row) => ({
    ...line,
    row,
    lit: true,
    delay: 0,
  })),
  notes: staying(notes).map((note) => ({ ...note, leaving: true })),
});

export const editScene = ({ lines }: Scene, code: string): Scene => ({
  lines: code.split("\n").map((text, row) => ({
    id: staying(lines)[row]?.id ?? nextId++,
    text,
    row,
    lit: true,
    leaving: false,
    delay: 0,
  })),
  notes: [],
});

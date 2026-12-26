export interface Theme {
  name: string;
  // Value of the THME axis of the font
  axis: number;
  background: string;
  // Used by the glyphs that have no color of their own
  text: string;
  accent: string;
}

export const themes: Theme[] = [
  {
    name: "Tokyo Night",
    axis: 5,
    background: "#13141f",
    text: "#c0caf5",
    accent: "#7aa2f7",
  },
  {
    name: "Dracula",
    axis: 2,
    background: "#1e1f29",
    text: "#f8f8f2",
    accent: "#ff79c6",
  },
  {
    name: "Monokai",
    axis: 4,
    background: "#1d1e19",
    text: "#f8f8f2",
    accent: "#a6e22e",
  },
  {
    name: "One Dark",
    axis: 3,
    background: "#1b1e24",
    text: "#abb2bf",
    accent: "#e5c07b",
  },
  {
    name: "Vercel",
    axis: 1,
    background: "#000000",
    text: "#ededed",
    accent: "#f75f8f",
  },
];

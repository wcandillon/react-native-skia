export interface Star {
  /** From the center of the galaxy, in widths of the screen. */
  x: number;
  y: number;
  r: number;
  color: string;
  opacity: number;
}

// The same sky every time, on every phone.
const createRandom = (seed: number) => () => {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};

const ARMS = 2;
const TILT = -0.5;
const CORE = ["#fff4dd", "#ffdca8", "#ffc37d"];
const ARM = ["#ffffff", "#cfe0ff", "#9dc0ff", "#ffb3d1"];
const FIELD = ["#ffffff", "#b9ccf5", "#ffe2bf"];

const createStars = (count: number, seed: number, size: number) => {
  const random = createRandom(seed);
  const spread = () => random() + random() + random() - 1.5;
  const pick = (colors: string[]) =>
    colors[Math.floor(random() * colors.length)];
  return new Array(count).fill(0).map((_, i): Star => {
    // A few large stars, many small ones.
    const magnitude = random() ** 6;
    const r = size * (0.6 + 1.9 * magnitude);
    const opacity = size * (0.35 + 0.65 * Math.max(random() * 0.8, magnitude));
    if (i % 4 === 0) {
      return {
        x: (random() - 0.5) * 1.1,
        y: (random() - 0.5) * 2.4,
        r,
        color: pick(FIELD),
        opacity,
      };
    }
    const distance = 0.04 + 0.62 * random() ** 0.8;
    const angle =
      ((i % ARMS) * 2 * Math.PI) / ARMS + distance * 9 + spread() * 0.55;
    const along = Math.cos(angle) * distance + spread() * 0.03;
    const across = (Math.sin(angle) * distance + spread() * 0.03) * 0.62;
    return {
      x: along * Math.cos(TILT) - across * Math.sin(TILT),
      y: along * Math.sin(TILT) + across * Math.cos(TILT),
      r,
      color: pick(distance < 0.16 ? CORE : ARM),
      opacity,
    };
  });
};

/** The stars the black hole bends. */
export const STARS = createStars(800, 7, 1);

/** Smaller and fainter ones behind, which never move. */
export const DUST = createStars(1700, 11, 0.6);

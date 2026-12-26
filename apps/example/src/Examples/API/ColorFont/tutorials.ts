export interface Note {
  // The code that the note is about: its first occurrence in the step
  on: string;
  text: string;
}

export interface Step {
  // A complete SkSL shader: the text shown on the screen is the very string
  // that Skia compiles. Lines are 45 characters at most, so that they fit on a
  // phone in portrait.
  code: string;
  notes: Note[];
}

const metaballs: Step[] = [
  {
    code: `uniform float2 size;
uniform float time;

half4 main(float2 xy) {
  float2 uv = xy / size;
  return half4(uv, 1, 1);
}`,
    notes: [
      { on: "float2 xy", text: "the pixel to color" },
      { on: "half4(uv, 1, 1)", text: "red, green, blue, alpha" },
    ],
  },
  {
    code: `uniform float2 size;
uniform float time;

half4 main(float2 xy) {
  float2 uv = (xy - 0.5 * size) / size.y;
  float d = length(uv) - 0.2;
  return half4(float3(abs(d) * 3), 1);
}`,
    notes: [
      { on: "xy - 0.5 * size", text: "put the origin at the center" },
      { on: "length(uv)", text: "distance" },
      { on: "0.2", text: "radius" },
    ],
  },
  {
    code: `uniform float2 size;
uniform float time;

half4 main(float2 xy) {
  float2 uv = (xy - 0.5 * size) / size.y;
  float d = length(uv) - 0.2;
  float glow = 0.01 / abs(d);
  return half4(float3(glow), 1);
}`,
    notes: [
      { on: "0.01 / abs(d)", text: "the closer to the edge, the brighter" },
    ],
  },
  {
    code: `uniform float2 size;
uniform float time;

half4 main(float2 xy) {
  float2 uv = (xy - 0.5 * size) / size.y;
  float2 step = float2(2, 3);
  float d = 1;
  for (float i = 0; i < 6; i++) {
    float2 c = cos(time + i * step) / 4;
    float ball = distance(uv, c) - 0.1;
    d = min(d, ball);
  }
  float glow = 0.01 / abs(d);
  return half4(float3(glow), 1);
}`,
    notes: [
      { on: "i < 6", text: "six circles" },
      { on: "i * step", text: "each on its own path" },
      { on: "min(d, ball)", text: "keep the closest" },
    ],
  },
  {
    code: `uniform float2 size;
uniform float time;

half4 main(float2 xy) {
  float2 uv = (xy - 0.5 * size) / size.y;
  float2 step = float2(2, 3);
  float d = 1;
  for (float i = 0; i < 6; i++) {
    float2 c = cos(time + i * step) / 4;
    float ball = distance(uv, c) - 0.1;
    float h = max(0.25 - abs(ball - d), 0);
    d = min(d, ball) - h * h;
  }
  float glow = 0.01 / abs(d);
  return half4(float3(glow), 1);
}`,
    notes: [
      {
        on: "max(0.25 - abs(ball - d), 0)",
        text: "are two shapes about to touch?",
      },
      { on: "h * h", text: "then melt them together" },
    ],
  },
  {
    code: `uniform float2 size;
uniform float time;

half4 main(float2 xy) {
  float2 uv = (xy - 0.5 * size) / size.y;
  float2 step = float2(2, 3);
  float d = 1;
  for (float i = 0; i < 6; i++) {
    float2 c = cos(time + i * step) / 4;
    float ball = distance(uv, c) - 0.1;
    float h = max(0.25 - abs(ball - d), 0);
    d = min(d, ball) - h * h;
  }
  float glow = 0.01 / abs(d);
  glow += smoothstep(0, -0.2, d);
  float3 hue = uv.xyx * 4 + float3(0, 2, 4);
  float3 color = 0.6 + 0.4 * cos(hue + time);
  color *= glow;
  return half4(color, 1);
}`,
    notes: [
      { on: "smoothstep(0, -0.2, d)", text: "a light inside" },
      {
        on: "0.6 + 0.4 * cos(hue + time)",
        text: "a cosine is a color palette",
      },
    ],
  },
];

const gyroid: Step[] = [
  {
    code: `uniform float2 size;
uniform float time;

half4 main(float2 xy) {
  float2 uv = (xy - 0.5 * size) / size.y;
  float3 ray = normalize(float3(uv, 1));
  return half4(ray + 0.5, 1);
}`,
    notes: [
      {
        on: "normalize(float3(uv, 1))",
        text: "from the eye, through the pixel",
      },
      { on: "ray + 0.5", text: "its direction, as a color" },
    ],
  },
  {
    code: `uniform float2 size;
uniform float time;

half4 main(float2 xy) {
  float2 uv = (xy - 0.5 * size) / size.y;
  float3 ray = normalize(float3(uv, 1));
  float3 color = float3(0);
  float z = 1.5;
  for (int i = 0; i < 60; i++) {
    float3 p = float3(0, 0, -3) + ray * z;
    float d = length(p) - 1;
    d = 0.01 + abs(d) / 2;
    color += 1 / d;
    z += d;
  }
  return half4(1 - exp(-color / 900), 1);
}`,
    notes: [
      { on: "i < 60", text: "walk along the ray" },
      { on: "length(p) - 1", text: "distance to a sphere" },
      { on: "1 / d", text: "collect light on the way" },
    ],
  },
  {
    code: `uniform float2 size;
uniform float time;

half4 main(float2 xy) {
  float2 uv = (xy - 0.5 * size) / size.y;
  float3 ray = normalize(float3(uv, 1));
  float3 color = float3(0);
  float z = 1.5;
  for (int i = 0; i < 60; i++) {
    float3 p = float3(0, 0, -3) + ray * z;
    float3 q = p * 5 + time;
    float d = dot(sin(q), cos(q.yzx)) / 8;
    d = max(length(p) - 1, abs(d));
    d = 0.01 + abs(d) / 2;
    color += 1 / d;
    z += d;
  }
  return half4(1 - exp(-color / 900), 1);
}`,
    notes: [
      { on: "dot(sin(q), cos(q.yzx))", text: "a gyroid, in one line" },
      { on: "max(length(p) - 1, abs(d))", text: "carved out of the sphere" },
    ],
  },
  {
    code: `uniform float2 size;
uniform float time;

half4 main(float2 xy) {
  float2 uv = (xy - 0.5 * size) / size.y;
  float3 ray = normalize(float3(uv, 1));
  float3 color = float3(0);
  float z = 1.5;
  for (int i = 0; i < 60; i++) {
    float3 p = float3(0, 0, -3) + ray * z;
    float3 q = p * 5 + time;
    float d = dot(sin(q), cos(q.yzx)) / 8;
    d = max(length(p) - 1, abs(d));
    d = 0.01 + abs(d) / 2;
    float3 hue = p.y * 2 + float3(0, 1, 2);
    color += (1 + cos(hue + time)) / d;
    z += d;
  }
  return half4(1 - exp(-color / 900), 1);
}`,
    notes: [
      { on: "float3(0, 1, 2)", text: "shift red, green and blue" },
      { on: "cos(hue + time)", text: "and let them drift" },
    ],
  },
];

const silk: Step[] = [
  {
    code: `uniform float2 size;
uniform float time;

half4 main(float2 xy) {
  float2 uv = 3 * xy / size.x;
  float fold = abs(cos(uv.x + uv.y + time));
  return half4(float3(0.1 / fold), 1);
}`,
    notes: [
      { on: "abs(cos(uv.x + uv.y + time))", text: "zero along the diagonals" },
      { on: "0.1 / fold", text: "so that is where it glows" },
    ],
  },
  {
    code: `uniform float2 size;
uniform float time;

half4 main(float2 xy) {
  float2 uv = 3 * xy / size.x;
  uv.x += 0.6 * cos(uv.y * 2 + time);
  uv.y += 0.6 * cos(uv.x + time);
  float fold = abs(cos(uv.x + uv.y + time));
  return half4(float3(0.1 / fold), 1);
}`,
    notes: [
      { on: "0.6 * cos(uv.y * 2 + time)", text: "push the space sideways" },
      { on: "0.6 * cos(uv.x + time)", text: "then up and down" },
    ],
  },
  {
    code: `uniform float2 size;
uniform float time;

half4 main(float2 xy) {
  float2 uv = 3 * xy / size.x;
  for (float i = 1; i < 7; i++) {
    float2 bend = uv.yx * float2(2, 1) * i;
    uv += 0.6 * cos(bend + time) / i;
  }
  float fold = abs(cos(uv.x + uv.y + time));
  return half4(float3(0.1 / fold), 1);
}`,
    notes: [
      { on: "i < 7", text: "again, six times" },
      { on: "/ i", text: "smaller waves" },
    ],
  },
  {
    code: `uniform float2 size;
uniform float time;

half4 main(float2 xy) {
  float2 uv = 3 * xy / size.x;
  for (float i = 1; i < 7; i++) {
    float2 bend = uv.yx * float2(2, 1) * i;
    uv += 0.6 * cos(bend + time) / i;
  }
  float fold = abs(cos(uv.x + uv.y + time));
  float3 hue = uv.x + float3(0, 1, 2);
  float3 color = 0.5 + 0.5 * cos(hue);
  return half4(color * 0.15 / fold, 1);
}`,
    notes: [{ on: "cos(hue)", text: "the position picks the color" }],
  },
];

export const tutorials = [
  { name: "metaballs", steps: metaballs },
  { name: "gyroid", steps: gyroid },
  { name: "silk", steps: silk },
];

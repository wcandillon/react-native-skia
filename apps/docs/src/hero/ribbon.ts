/// <reference types="@webgpu/types" />
/**
 * The wordmark of the home page, written in 3D and settling into the logo.
 *
 * 1. The page is tilted back around the x axis, its grid in perspective. A
 *    brush writes "Skia" as a tube of colored glass hovering above it, its
 *    shadow on the page.
 * 2. Once the word is written, the page tilts back to face the viewer. The
 *    tube comes down onto it and, as it does, its glass settles into the
 *    flat colors of the logo and its shadow fades.
 *
 * The ribbon is a vector brush: a round nib swept along the centerline, per
 * pixel, in one WebGPU pass (the brush sweep of the vector ribbon demo of
 * Reframe). Every frame, the control points of the path are placed in 3D
 * and projected through a perspective camera here, with the radius of the
 * nib where they are: the brush sweeps in screen space, so the ribbon stays
 * a round tube from every angle instead of a decal on a tilted plane. The
 * shadow is a second set of segments after the first in the storage buffer,
 * projected onto the page, with a soft nib.
 *
 * For a pixel, every segment is marched backwards with Lipschitz steps: the
 * last stamp of the nib that covers the pixel owns it. Later passes of the
 * ribbon are on top of earlier ones, so it goes over itself where the
 * letters cross and where the path doubles back. The owner says how far
 * along the ribbon the pixel is, which picks its hue, and where it is across
 * the ribbon, which shades it as a tube.
 */

import { CANVAS_BLEED, dot, STROKE_WIDTH, strokes, VIEW_BOX } from "./wordmark";

const RADIUS = STROKE_WIDTH / 2;
// Each cubic of the wordmark becomes this many quadratics.
const SPLIT = 4;
// Floats per segment: p1, cp, p2, lo, hi, where it is along the path (from,
// to), its hue (from, to), the radius of the nib (from, to), how fast the
// nib moves, whether a stroke starts with it, how soft its edge is, and how
// dark its shadow is.
const SEGMENT_STRIDE = 20;
// The dot of the i: the radius of the circle the brush dabs, and how long the
// dab takes, as if it were this long a stretch of the path.
const DOT_RING = 1.5;
const DOT_TIME = 50;

// The hues along the path, from the start of the S to the tail of the a, as
// in the logo: the S from teal to blue, the k from violet through magenta to
// coral, the i from orange to yellow, the a from lime to green, then back to
// teal.
const HUES: [number, string][] = [
  [0.0, "#40CFC6"],
  [0.1, "#3DBCE6"],
  [0.19, "#6191E6"],
  [0.29, "#9A60E0"],
  [0.43, "#D9569F"],
  [0.54, "#FF6461"],
  [0.62, "#FF9B5C"],
  [0.7, "#FCC95A"],
  [0.78, "#B3E36B"],
  [0.9, "#46DD88"],
  [1.0, "#40CFC6"],
];
const STOPS = HUES.length;
// How much of the page the shadow of the ribbon darkens.
const PAGE_SHADOW = { light: 0.16, dark: 0.45 };

// The brush writes the word in this long. The page turns from its tilt to
// face the viewer in one motion, in this long from the start: slowly while
// the word is written, fastest as it is done, then easing to rest as the
// glass settles into the logo.
const WRITE_MS = 3000;
const TURN_MS = 4800;
const TILT = (58 * Math.PI) / 180;
// How far the eye is from the page, in widths of the title.
const FOCAL = 1.5;
// How high the tube hovers above the page while it is written, in units of
// the wordmark, and where its shadow falls for every unit of height, on
// the page: to the right and toward the viewer. And how soft the shadow is
// for every unit of height.
const HOVER = 14;
const LIGHT_SLOPE = { x: 0.35, y: 0.6 };
const SOFTNESS = 0.9;

// The grid on the page: how many columns across the title, the half size of
// a mark in CSS pixels, and how visible it is.
const GRID = { columns: 18, arm: 3, alpha: { light: 0.32, dark: 0.22 } };

const shader = /* wgsl */ `
const STOPS = ${STOPS};
// The light, from the top left and leaning toward the viewer.
const LIGHT = vec3f(-0.42, -0.62, 0.66);
// A pass of the ribbon starts to shade another one this far along the path
// from it, and fully from four times as far: closer, it is the same pass
// bending.
const SELF = ${3 * RADIUS}.0;

struct Uniforms {
  // How far the glass has settled into the flat logo.
  flatten: f32,
  pad0: f32,
  // The last segment drawn so far, and how much of it.
  endSegment: u32,
  endT: f32,
  // How much of the page the shadow darkens, where the segments of the
  // shadow start in the buffer, and whether there is one.
  shadow: f32,
  count: u32,
  lifted: f32,
  pad1: f32,
  // The hues in Oklab, then where each one is along the path.
  stops: array<vec4f, STOPS>,
}
@group(0) @binding(0) var<uniform> u: Uniforms;

// In pixels of the canvas.
struct Segment {
  p1: vec2f,
  cp: vec2f,
  p2: vec2f,
  lo: vec2f,
  hi: vec2f,
  arc: vec2f,
  hue: vec2f,
  radius: vec2f,
  speed: f32,
  start: f32,
  soft: f32,
  dark: f32,
}
@group(0) @binding(1) var<storage, read> segments: array<Segment>;

// One triangle that covers the canvas.
@vertex
fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}

fn bezier(s: Segment, t: f32) -> vec2f {
  let m = 1.0 - t;
  return m * m * s.p1 + 2.0 * m * t * s.cp + t * t * s.p2;
}

fn tangentAt(s: Segment, t: f32) -> vec2f {
  let d = 2.0 * (1.0 - t) * (s.cp - s.p1) + 2.0 * t * (s.p2 - s.cp);
  let l = length(d);
  return select(vec2f(1.0, 0.0), d / l, l > 1e-6);
}

fn radiusAt(s: Segment, t: f32) -> f32 {
  return mix(s.radius.x, s.radius.y, t);
}

// The round nib at t, as a distance from p: negative inside.
fn valueAt(s: Segment, t: f32, p: vec2f) -> f32 {
  return distance(p, bezier(s, t)) - radiusAt(s, t);
}

struct Hit {
  covered: bool,
  t: f32,
  fmin: f32,
}

// The last stamp of a segment, from start back to 0, that covers p: the
// march steps back by as much as the nib can move, or grow, without
// reaching p. It goes on until p is deep enough under the nib for its edge,
// as soft as the segment says.
fn sweepSegment(s: Segment, p: vec2f, start: f32) -> Hit {
  let owner = 0.5;
  let slack = 0.125;
  let enough = 0.5 - max(s.soft, 1.0);
  let invL = 1.0 / max(s.speed + abs(s.radius.y - s.radius.x), 1e-4);
  var hit = Hit(false, 0.0, 1e9);
  var t = start;
  var above = start;
  for (var k = 0u; k < 2048u; k++) {
    let v = valueAt(s, t, p);
    hit.fmin = min(hit.fmin, v);
    if (!hit.covered && v <= owner) {
      hit.covered = true;
      hit.t = start;
      if (t < start) {
        var lo = t;
        var hi = above;
        for (var it = 0; it < 14; it++) {
          let mid = 0.5 * (lo + hi);
          if (valueAt(s, mid, p) <= owner) {
            lo = mid;
          } else {
            hi = mid;
          }
        }
        hit.t = lo;
      }
    }
    if ((hit.covered && hit.fmin <= enough) || t <= 0.0) {
      break;
    }
    above = t;
    let level = min(hit.fmin, owner) - slack;
    t = max(t - (v - level) * invL, 0.0);
  }
  return hit;
}

struct Owner {
  covered: bool,
  // In the buffer.
  segment: u32,
  t: f32,
  fmin: f32,
  // How far along the path the owner is.
  arc: f32,
}

struct Owners {
  top: Owner,
  under: Owner,
}

fn noOwner() -> Owner {
  return Owner(false, 0u, 0.0, 1e9, 0.0);
}

// The segments from base in path order: the last chain of them that covers
// the pixel is on top, the chain before it is under it.
fn sweep(p: vec2f, base: u32) -> Owners {
  var top = noOwner();
  var under = noOwner();
  var prevWithin = false;
  var chainMin = 1e9;
  var inChain = false;
  for (var i = 0u; i <= u.endSegment; i++) {
    let s = segments[base + i];
    var within = false;
    if (all(p >= s.lo) && all(p <= s.hi)) {
      let h = sweepSegment(s, p, select(1.0, u.endT, i == u.endSegment));
      within = h.fmin <= max(s.soft, 1.0);
      if (!(within && prevWithin)) {
        chainMin = 1e9;
        inChain = false;
      }
      chainMin = min(chainMin, h.fmin);
      if (inChain) {
        top.fmin = chainMin;
      }
      if (h.covered) {
        if (!inChain) {
          under = top;
        }
        top = Owner(true, base + i, h.t, chainMin, mix(s.arc.x, s.arc.y, h.t));
        inChain = true;
      }
    } else {
      inChain = false;
    }
    prevWithin = within;
  }
  return Owners(top, under);
}

const LAB_TO_LMS = mat3x3f(
  1.0, 1.0, 1.0,
  0.3963377774, -0.1055613458, -0.0894841775,
  0.2158037573, -0.0638541728, -1.2914855480
);
const LMS_TO_RGB = mat3x3f(
  4.0767416621, -1.2684380046, -0.0041960863,
  -3.3077115913, 2.6097574011, -0.7034186147,
  0.2309699292, -0.3413193965, 1.7076147010
);

// The hue at h along the path, blended in Oklab between the stops around
// it, in linear sRGB. The last stop is the first one again.
fn pigment(h: f32) -> vec3f {
  let x = fract(h);
  var lab = u.stops[0].xyz;
  for (var i = 1; i < STOPS; i++) {
    let a = u.stops[i - 1];
    let b = u.stops[i];
    if (x >= a.w && x <= b.w) {
      lab = mix(a.xyz, b.xyz, (x - a.w) / max(b.w - a.w, 1e-4));
    }
  }
  let lms = LAB_TO_LMS * lab;
  return saturate(LMS_TO_RGB * (lms * lms * lms));
}

// Highlights roll off into white instead of clipping each channel.
fn shoulder(c: vec3f) -> vec3f {
  let knee = 0.8;
  let over = max(c - vec3f(knee), vec3f(0.0));
  let rolled = vec3f(knee) + (1.0 - knee) * (vec3f(1.0) - exp(-over / (1.0 - knee)));
  let soft = select(rolled, c, c <= vec3f(knee));
  // What a channel cannot hold spills into the others: bright hues whiten.
  let spill = max(max(c.r, c.g), c.b) - max(max(soft.r, soft.g), soft.b);
  return min(soft + vec3f(0.6 * max(spill, 0.0)), vec3f(1.0));
}

fn encode(rgb: vec3f) -> vec3f {
  let c = saturate(rgb);
  return mix(
    12.92 * c,
    1.055 * pow(c, vec3f(1.0 / 2.4)) - 0.055,
    step(vec3f(0.0031308), c)
  );
}

// Where p is across the ribbon, from the spine, in radii. The owner is the
// last stamp over p, which p is at the back of: what is behind it is inside
// the ribbon, except before the first stamp of a stroke, in its round cap.
fn across(o: Owner, p: vec2f) -> vec2f {
  let s = segments[o.segment];
  let q = p - bezier(s, o.t);
  let tangent = tangentAt(s, o.t);
  var side = q - tangent * min(dot(q, tangent), 0.0);
  if (s.start > 0.5 && dot(p - s.p1, tangentAt(s, 0.0)) < 0.0) {
    side = p - s.p1;
  }
  return side / radiusAt(s, o.t);
}

// The ribbon as a tube of colored glass, settling into the flat colors of
// the logo. Linear light.
fn shade(o: Owner, p: vec2f) -> vec3f {
  let s = segments[o.segment];
  var side = across(o, p);
  side /= max(length(side), 1.0);
  let tangent = tangentAt(s, o.t);
  let lean = dot(side, vec2f(-tangent.y, tangent.x));
  let gloss = 1.0 - u.flatten;

  // The hue along the path, leaning toward the next one on one side of the
  // ribbon and the previous one on the other, as a gradient of the logo
  // would across a stroke.
  let hue = mix(s.hue.x, s.hue.y, o.t) + 0.025 * lean * gloss;
  let color = pigment(hue);
  if (gloss <= 0.0) {
    return color;
  }

  // The tube as the camera sees it: its normal faces the eye on the spine
  // and leans away toward the edges, whichever way the tube runs.
  let normal = vec3f(side, sqrt(max(1.0 - dot(side, side), 0.0)));
  // How thick the tube is in front of p: one on the spine, none at the edge.
  let thick = normal.z;

  // Light through the glass: the further it goes, the deeper the color.
  let body = pow(max(color, vec3f(1e-3)), vec3f(mix(0.45, 1.35, thick)));
  let light = normalize(LIGHT);
  let halfway = normalize(light + vec3f(0.0, 0.0, 1.0));
  let facing = dot(normal, light);
  // Light wraps around the tube: glass is never dark on its far side.
  let diffuse = saturate((facing + 0.6) / 1.6);
  var lit = body * (0.55 + 0.6 * diffuse);
  // A sharp highlight on the glass, and a broad sheen.
  let h = max(dot(normal, halfway), 0.0);
  lit += vec3f(0.55 * pow(h, 60.0) + 0.08 * pow(h, 6.0));
  // At grazing angles the rim takes the hue that follows, pearly.
  let rim = pow(1.0 - thick, 3.0);
  lit = mix(lit, pigment(hue + 0.08) * 1.15, 0.45 * rim);
  return mix(color, shoulder(lit), gloss);
}

fn coverage(o: Owner) -> f32 {
  return select(0.0, saturate(0.5 - o.fmin), o.covered);
}

// The shadow is softer the higher the tube: its nib is wider by half its
// softness, which fades in over the whole of it.
fn shadowCoverage(o: Owner) -> f32 {
  let s = segments[o.segment];
  let soft = max(s.soft, 1.0);
  let cover = saturate((0.5 - o.fmin) / soft) * s.dark;
  return select(0.0, cover, o.covered);
}

// How much of the shadow of a caster falls on an owner: only from further
// along the path, fading in with how far, so that where the path bends
// back on itself, as in the loop of the k, its edge is soft.
fn selfShadow(o: Owner, caster: Owner) -> f32 {
  if (!caster.covered) {
    return 0.0;
  }
  return shadowCoverage(caster) * smoothstep(SELF, 4.0 * SELF, caster.arc - o.arc);
}

@fragment
fn fs(@builtin(position) position: vec4f) -> @location(0) vec4f {
  let p = position.xy;
  let owners = sweep(p, 0u);
  var dropped = 0.0;
  var casters = Owners(noOwner(), noOwner());
  if (u.lifted > 0.0) {
    casters = sweep(p, u.count);
    dropped = max(shadowCoverage(casters.top), shadowCoverage(casters.under));
  }

  // On the page, premultiplied: the shadow, then the ribbon over it.
  var color = vec4f(0.0, 0.0, 0.0, u.shadow * dropped);
  if (owners.under.covered) {
    let deep = mix(1.0, 0.72, 1.0 - u.flatten);
    let ink = vec4f(shade(owners.under, p) * deep, 1.0);
    color = mix(color, ink, coverage(owners.under));
  }
  if (owners.top.covered) {
    var ink = shade(owners.top, p);
    // What comes later along the path is above: its shadow falls on this.
    ink *= 1.0 - 0.3 * max(
      selfShadow(owners.top, casters.top),
      selfShadow(owners.top, casters.under)
    );
    color = mix(color, vec4f(ink, 1.0), coverage(owners.top));
  }
  return vec4f(encode(color.rgb / max(color.a, 1e-4)) * color.a, color.a);
}
`;

const srgbToLinear = (c: number) =>
  c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4);

// The hues are #RRGGBB colors.
const parseHex = (color: string) =>
  [1, 3, 5].map((at) => parseInt(color.slice(at, at + 2), 16) / 255);

const srgbToOklab = (color: string) => {
  const [r, g, b] = parseHex(color).map(srgbToLinear);
  const l = Math.cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
  const m = Math.cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
  const s = Math.cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
  return [
    0.2104542553 * l + 0.793617785 * m - 0.0040720468 * s,
    1.9779984951 * l - 2.428592205 * m + 0.4505937099 * s,
    0.0259040371 * l + 0.7827717662 * m - 0.808675766 * s,
  ];
};

const clamp01 = (x: number) => Math.min(Math.max(x, 0), 1);
const easeInOutSine = (t: number) => (1 - Math.cos(Math.PI * t)) / 2;
const smoothstep = (a: number, b: number, x: number) => {
  const t = clamp01((x - a) / (b - a));
  return t * t * (3 - 2 * t);
};

type Point = [number, number];
type Quad = [Point, Point, Point];
type Cubic = [Point, Point, Point, Point];

const lerp = (a: Point, b: Point, t: number): Point => [
  a[0] + (b[0] - a[0]) * t,
  a[1] + (b[1] - a[1]) * t,
];
const near = (a: Point, b: Point) => Math.hypot(a[0] - b[0], a[1] - b[1]) < 1;

/**
 * A cubic as SPLIT quadratics: each piece of it, cut with de Casteljau, by
 * the quadratic that leaves and arrives at its ends as close as it can.
 */
const toQuads = ([p0, c1, c2, p3]: Cubic): Quad[] => {
  const quads: Quad[] = [];
  let rest: Point[] = [p0, c1, c2, p3];
  for (let piece = SPLIT; piece > 0; piece--) {
    const t = 1 / piece;
    const [a, b, c, d] = rest;
    const ab = lerp(a, b, t);
    const bc = lerp(b, c, t);
    const cd = lerp(c, d, t);
    const abc = lerp(ab, bc, t);
    const bcd = lerp(bc, cd, t);
    const end = lerp(abc, bcd, t);
    quads.push([
      a,
      [
        (3 * (ab[0] + abc[0]) - a[0] - end[0]) / 4,
        (3 * (ab[1] + abc[1]) - a[1] - end[1]) / 4,
      ],
      end,
    ]);
    rest = [end, bcd, cd, d];
  }
  return quads;
};

/**
 * The cubics of a stroke of the wordmark: its absolute M and C commands, the
 * only ones it uses. A move within a stroke starts where the last curve ended.
 */
const parseStroke = (path: string) => {
  const tokens = path.match(/[MC]|-?(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?/gi) ?? [];
  const cubics: Cubic[] = [];
  let at = 0;
  let command = "";
  let current: Point = [0, 0];
  const next = (): Point => [
    parseFloat(tokens[at++]),
    parseFloat(tokens[at++]),
  ];
  while (at < tokens.length) {
    if (/^[MC]$/i.test(tokens[at])) {
      command = tokens[at++];
    }
    if (command === "M") {
      current = next();
      command = "";
    } else if (command === "C") {
      const c1 = next();
      const c2 = next();
      const to = next();
      cubics.push([current, c1, c2, to]);
      current = to;
    } else {
      throw new Error(`Unexpected path data at ${tokens[at]}.`);
    }
  }
  return cubics;
};

const quadLength = ([a, b, c]: Quad) => {
  let length = 0;
  let last = a;
  for (let i = 1; i <= 16; i++) {
    const t = i / 16;
    const point = lerp(lerp(a, b, t), lerp(b, c, t), t);
    length += Math.hypot(point[0] - last[0], point[1] - last[1]);
    last = point;
  }
  return length;
};

/** The dot of the i as quadratics: a small circle, from its top, clockwise. */
const dotQuads = () => {
  const quads: Quad[] = [];
  const pieces = 8;
  const reach = DOT_RING / Math.cos(Math.PI / pieces);
  const at = (angle: number, r: number): Point => [
    dot.x + r * Math.cos(angle),
    dot.y + r * Math.sin(angle),
  ];
  for (let i = 0; i < pieces; i++) {
    const a = -Math.PI / 2 + (2 * Math.PI * i) / pieces;
    const b = a + (2 * Math.PI) / pieces;
    quads.push([at(a, DOT_RING), at((a + b) / 2, reach), at(b, DOT_RING)]);
  }
  return quads;
};

interface Piece {
  quad: Quad;
  // Along the path, as the brush times it.
  arc: [number, number];
  hue: [number, number];
  start: boolean;
}

/**
 * The pieces of the brush in the order it draws them, in the units of the
 * wordmark: the strokes, with the dot of the i dabbed once its stem is
 * down.
 */
const path = (() => {
  const strokeQuads = strokes.map((stroke) => parseStroke(stroke).map(toQuads));
  const written = strokeQuads
    .flat(2)
    .reduce((sum, quad) => sum + quadLength(quad), 0);
  // The hue of the dot is the one of the top of the i: the quad that starts
  // closest to it.
  let along = 0;
  let dotHue = 0;
  let closest = Infinity;
  for (const quad of strokeQuads.flat(2)) {
    const gap = Math.hypot(quad[0][0] - dot.x, quad[0][1] - dot.y);
    if (gap < closest) {
      closest = gap;
      dotHue = along / written;
    }
    along += quadLength(quad);
  }
  const pieces: Piece[] = [];
  let arc = 0;
  let hue = 0;
  strokeQuads.forEach((cubics) => {
    cubics.forEach((quads, c) => {
      quads.forEach((quad, q) => {
        const length = quadLength(quad);
        pieces.push({
          quad,
          arc: [arc, arc + length],
          hue: [hue, hue + length / written],
          start: c === 0 && q === 0,
        });
        arc += length;
        hue += length / written;
      });
      if (near(quads[SPLIT - 1][2], [dot.after.x, dot.after.y])) {
        dotQuads().forEach((quad, k) => {
          pieces.push({
            quad,
            arc: [arc, arc + DOT_TIME / 8],
            hue: [dotHue, dotHue],
            start: k === 0,
          });
          arc += DOT_TIME / 8;
        });
      }
    });
  });
  return {
    pieces,
    ends: pieces.map((piece) => piece.arc[1]),
    total: arc,
  };
})();
const COUNT = path.pieces.length;

/** Where the scene is at a time since the start. */
const sceneAt = (elapsed: number) => {
  const writing = clamp01(elapsed / WRITE_MS);
  const turn = clamp01(elapsed / TURN_MS);
  // One ease over the whole turn, its fastest a little past the middle.
  const turned = easeInOutSine(Math.pow(turn, 1.2));
  // The glass settles once the word is written, and is done as the page
  // faces the viewer.
  const settle = WRITE_MS / TURN_MS;
  return {
    // How far along the path the brush is.
    tip: path.total * easeInOutSine(writing),
    tilt: TILT * (1 - turned),
    hover: HOVER * (1 - turned),
    flatten: easeInOutSine(clamp01((turn - settle) / (1 - settle))),
    done: elapsed >= TURN_MS,
  };
};

/** The size of the title in CSS pixels, and how to draw in it. */
export interface RibbonLayout {
  width: number;
  height: number;
  pixelRatio: number;
  dark: boolean;
  /** No animation: the visitor prefers reduced motion. */
  still: boolean;
}

export interface Ribbon {
  /** A new layout: a resize, another theme. */
  update(layout: RibbonLayout): void;
  destroy(): void;
}

interface Shared {
  device: GPUDevice;
  format: GPUTextureFormat;
  pipeline: GPURenderPipeline;
}

const prepare = async (): Promise<Shared> => {
  const adapter = await navigator.gpu?.requestAdapter();
  if (!adapter) {
    throw new Error("WebGPU is not available.");
  }
  const device = await adapter.requestDevice();
  const format = navigator.gpu.getPreferredCanvasFormat();
  const module = device.createShaderModule({ code: shader });
  const pipeline = await device.createRenderPipelineAsync({
    layout: "auto",
    vertex: { module },
    fragment: { module, targets: [{ format }] },
  });
  return { device, format, pipeline };
};

// Made once for the page, whatever the number of times the ribbon is mounted.
// A canvas can only be drawn to by the device it was last configured with:
// two mounts with a device each, as React does in development, would fight
// over it.
let shared: Promise<Shared> | null = null;

// The fields of the uniforms, in floats.
const AT = {
  flatten: 0,
  endSegment: 2,
  endT: 3,
  shadow: 4,
  count: 5,
  lifted: 6,
  stops: 8,
};

/** What the brush draws in a frame. */
interface Stroke {
  /** How far along the path the brush is. */
  tip: number;
  /** How far the glass has settled into the flat logo. */
  flatten: number;
  /** Whether the ribbon casts a shadow. */
  lifted: boolean;
  /** How much of the page the shadow darkens. */
  shadow: number;
}

/**
 * The brush on a WebGPU canvas: the wordmark fitted to a box of its pixels,
 * seen through a camera that can tilt the page, written up to a point.
 */
const makeBrush = async (canvas: HTMLCanvasElement) => {
  shared ??= prepare().catch((error: unknown) => {
    shared = null;
    throw error;
  });
  const { device, format, pipeline } = await shared;
  const context = canvas.getContext("webgpu")!;
  context.configure({ device, format, alphaMode: "premultiplied" });

  const uniforms = new ArrayBuffer((AT.stops + STOPS * 4) * 4);
  const floats = new Float32Array(uniforms);
  const words = new Uint32Array(uniforms);
  const buffer = device.createBuffer({
    size: uniforms.byteLength,
    usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST,
  });
  // The ribbon, then its shadow.
  const data = new Float32Array(2 * COUNT * SEGMENT_STRIDE);
  const segments = device.createBuffer({
    size: data.byteLength,
    usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST,
  });
  const bindings = device.createBindGroup({
    layout: pipeline.getBindGroupLayout(0),
    entries: [
      { binding: 0, resource: { buffer } },
      { binding: 1, resource: { buffer: segments } },
    ],
  });
  HUES.forEach(([at, color], i) => {
    floats.set([...srgbToOklab(color), at], AT.stops + i * 4);
  });
  words[AT.count] = COUNT;

  // The box the wordmark is fitted to, in pixels, centered in the canvas.
  let box = { width: 1, height: 1 };

  /**
   * The camera at a tilt of the page: from a point of the wordmark, in its
   * units, and a height above the page, to the pixels of the canvas, with
   * how much nearer things look larger there.
   */
  const camera = (tilt: number) => {
    const scale = Math.min(
      box.width / VIEW_BOX.width,
      box.height / VIEW_BOX.height
    );
    const anchor = [
      VIEW_BOX.x + VIEW_BOX.width / 2,
      VIEW_BOX.y + VIEW_BOX.height / 2,
    ];
    const center = [canvas.width / 2, canvas.height / 2];
    const focal = FOCAL * box.width;
    const [c, s] = [Math.cos(tilt), Math.sin(tilt)];
    // The page turns around the x axis, its top away from the viewer.
    return ([u, v]: Point, height = 0) => {
      const x = (u - anchor[0]) * scale;
      const y = (v - anchor[1]) * scale;
      const z = height * scale;
      const k = focal / Math.max(focal - (y * s + z * c), 1);
      return {
        at: [center[0] + x * k, center[1] + (y * c - z * s) * k] as Point,
        k: k * scale,
      };
    };
  };

  /** The ribbon above the page, and its shadow on it. */
  const place = (tilt: number, hover: number, dark: number) => {
    const project = camera(tilt);
    const soft = 1 + SOFTNESS * hover * project([0, 0]).k;
    path.pieces.forEach((piece, index) => {
      const ribbon = piece.quad.map((point) => project(point, hover));
      const shadow = piece.quad.map(([u, v]) =>
        project([u + hover * LIGHT_SLOPE.x, v + hover * LIGHT_SLOPE.y])
      );
      const write = (
        slot: number,
        projected: { at: Point; k: number }[],
        grow: number,
        edge: number
      ) => {
        const [p1, cp, p2] = projected.map(({ at }) => at);
        const r1 = RADIUS * projected[0].k + grow;
        const r2 = RADIUS * projected[2].k + grow;
        const reach = Math.max(r1, r2) + edge + 1;
        data.set(
          [
            ...p1,
            ...cp,
            ...p2,
            Math.min(p1[0], cp[0], p2[0]) - reach,
            Math.min(p1[1], cp[1], p2[1]) - reach,
            Math.max(p1[0], cp[0], p2[0]) + reach,
            Math.max(p1[1], cp[1], p2[1]) + reach,
            ...piece.arc,
            ...piece.hue,
            r1,
            r2,
            2 *
              Math.max(
                Math.hypot(cp[0] - p1[0], cp[1] - p1[1]),
                Math.hypot(p2[0] - cp[0], p2[1] - cp[1])
              ),
            piece.start ? 1 : 0,
            edge,
            dark,
          ],
          slot * SEGMENT_STRIDE
        );
      };
      write(index, ribbon, 0, 1);
      write(COUNT + index, shadow, soft / 2, soft);
    });
  };

  /** Draws the ribbon as placed, up to the tip of the brush. */
  const draw = ({ tip, flatten, lifted, shadow }: Stroke) => {
    floats[AT.flatten] = flatten;
    floats[AT.lifted] = lifted ? 1 : 0;
    floats[AT.shadow] = shadow;
    // The piece the brush is in, and how far along it.
    let end = path.ends.findIndex((at) => at >= tip);
    end = end < 0 ? COUNT - 1 : end;
    const from = end > 0 ? path.ends[end - 1] : 0;
    words[AT.endSegment] = end;
    floats[AT.endT] = clamp01((tip - from) / (path.ends[end] - from));
    device.queue.writeBuffer(buffer, 0, uniforms);
    device.queue.writeBuffer(segments, 0, data);
    const encoder = device.createCommandEncoder();
    const pass = encoder.beginRenderPass({
      colorAttachments: [
        {
          view: context.getCurrentTexture().createView(),
          loadOp: "clear",
          storeOp: "store",
          clearValue: [0, 0, 0, 0],
        },
      ],
    });
    if (tip > 0) {
      pass.setPipeline(pipeline);
      pass.setBindGroup(0, bindings);
      pass.draw(3);
    }
    pass.end();
    device.queue.submit([encoder.finish()]);
  };

  return {
    camera,
    place,
    draw,
    /** A new size of the box the wordmark is fitted to, in pixels. */
    fit: (next: { width: number; height: number }) => {
      box = next;
    },
    destroy: () => {
      buffer.destroy();
      segments.destroy();
    },
  };
};

/**
 * Draws the wordmark into two canvases of the same size, one over the
 * other: the ribbon into a WebGPU one, the grid of the page under it into a
 * 2D one.
 */
export const mountRibbon = async (
  canvas: HTMLCanvasElement,
  sketch: HTMLCanvasElement,
  initial: RibbonLayout
): Promise<Ribbon> => {
  const brush = await makeBrush(canvas);
  const pen = sketch.getContext("2d")!;

  let layout = initial;
  const started = performance.now();
  let request = 0;
  let alive = true;
  // The size of the title in pixels, within the canvases that bleed past it.
  let title = { width: 1, height: 1 };

  /** The grid of the page, in perspective, fading toward its edges. */
  const grid = (tilt: number, elapsed: number) => {
    const { width, height } = sketch;
    pen.setTransform(1, 0, 0, 1, 0, 0);
    pen.clearRect(0, 0, width, height);
    const project = brush.camera(tilt);
    const scale = Math.min(
      title.width / VIEW_BOX.width,
      title.height / VIEW_BOX.height
    );
    const step = VIEW_BOX.width / GRID.columns;
    const arm = (GRID.arm * layout.pixelRatio) / scale;
    const reach = {
      x: (VIEW_BOX.width * (1 + 2 * CANVAS_BLEED.x)) / 2,
      y: (VIEW_BOX.height * (1 + 2 * CANVAS_BLEED.y)) / 2,
    };
    const cx = VIEW_BOX.x + VIEW_BOX.width / 2;
    const cy = VIEW_BOX.y + VIEW_BOX.height / 2;
    const shown =
      (layout.dark ? GRID.alpha.dark : GRID.alpha.light) *
      smoothstep(0, 600, elapsed);
    pen.lineWidth = layout.pixelRatio;
    pen.strokeStyle = layout.dark ? "#ffffff" : "#000000";
    const columns = Math.ceil(reach.x / step);
    const rows = Math.ceil(reach.y / step);
    for (let i = -columns; i <= columns; i++) {
      for (let j = -rows; j <= rows; j++) {
        const u = cx + i * step;
        const v = cy + j * step;
        const r = Math.hypot((u - cx) / reach.x, (v - cy) / reach.y);
        const alpha = shown * (1 - smoothstep(0.3, 0.8, r));
        if (alpha <= 0.005) {
          continue;
        }
        pen.globalAlpha = alpha;
        pen.beginPath();
        pen.moveTo(...project([u - arm, v - arm]).at);
        pen.lineTo(...project([u + arm, v + arm]).at);
        pen.moveTo(...project([u + arm, v - arm]).at);
        pen.lineTo(...project([u - arm, v + arm]).at);
        pen.stroke();
      }
    }
    pen.globalAlpha = 1;
  };

  const render = (elapsed: number) => {
    const scene = sceneAt(elapsed);
    brush.place(scene.tilt, scene.hover, 1 - scene.flatten);
    brush.draw({
      tip: scene.tip,
      flatten: scene.flatten,
      // Once the tube is on the page, it casts no shadow: no need to sweep
      // it.
      lifted: scene.hover > 0 && scene.flatten < 1,
      shadow: layout.dark ? PAGE_SHADOW.dark : PAGE_SHADOW.light,
    });
    grid(scene.tilt, elapsed);
    return scene.done;
  };

  // Every frame until the word lies flat; then the last frame stays.
  const loop = () => {
    if (!alive) {
      return;
    }
    const elapsed = layout.still ? Infinity : performance.now() - started;
    if (!render(elapsed)) {
      request = requestAnimationFrame(loop);
    }
  };

  const update = (next: RibbonLayout) => {
    layout = next;
    title = {
      width: next.width * next.pixelRatio,
      height: next.height * next.pixelRatio,
    };
    brush.fit(title);
    const width = Math.max(
      1,
      Math.round(title.width * (1 + 2 * CANVAS_BLEED.x))
    );
    const height = Math.max(
      1,
      Math.round(title.height * (1 + 2 * CANVAS_BLEED.y))
    );
    for (const target of [canvas, sketch]) {
      target.width = width;
      target.height = height;
    }
    cancelAnimationFrame(request);
    // Whatever the time since the last frame, this layout gets one now.
    loop();
  };

  update(initial);

  return {
    update,
    destroy: () => {
      alive = false;
      cancelAnimationFrame(request);
      brush.destroy();
    },
  };
};

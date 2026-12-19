"use client";

import Link from "next/link";
import { useEffect, useRef, useState } from "react";

import type { Ribbon, RibbonLayout } from "@/hero/ribbon";
import {
  CANVAS_BLEED,
  STROKE_WIDTH,
  VIEW_BOX,
  wordmark,
} from "@/hero/wordmark";
import { githubUrl } from "@/lib/layout.shared";

/**
 * The home page. The title is the "Skia" wordmark, drawn as a ribbon along
 * its centerline: with WebGPU, the ribbon written in 3D of
 * src/hero/ribbon.ts;
 * without it, a stroke with the same palette (see .hero-logo in global.css).
 */

// Until the client knows whether WebGPU runs, the title keeps its place
// empty: neither of the two wordmarks shows only to be swapped.
type Mode = "pending" | "ribbon" | "stroke";

const Stroke = () => (
  <svg
    viewBox={`${VIEW_BOX.x} ${VIEW_BOX.y} ${VIEW_BOX.width} ${VIEW_BOX.height}`}
    aria-hidden="true"
    className="hero-logo absolute inset-0 h-full w-full"
  >
    <defs>
      <linearGradient
        id="hero-logo-gradient"
        gradientUnits="userSpaceOnUse"
        x1="10"
        y1="0"
        x2="641"
        y2="0"
      >
        {Array.from({ length: 6 }, (_, i) => (
          <stop
            key={i}
            offset={i / 5}
            style={{ stopColor: `var(--hero-logo-${i})` }}
          />
        ))}
      </linearGradient>
    </defs>
    {wordmark.map((d) => (
      <path key={d} d={d} pathLength={1} strokeWidth={STROKE_WIDTH} />
    ))}
  </svg>
);

// The canvases of the wordmark reach past the title, for its shadow and grid.
const bleed = {
  left: `${-100 * CANVAS_BLEED.x}%`,
  top: `${-100 * CANVAS_BLEED.y}%`,
  width: `${100 * (1 + 2 * CANVAS_BLEED.x)}%`,
  height: `${100 * (1 + 2 * CANVAS_BLEED.y)}%`,
};

// The title grows with the screen up to the size of the wordmark, one pixel
// per unit, and stays short enough for the text and the buttons under it to
// show without scrolling.
const titleWidth = `min(${VIEW_BOX.width}px, 88vw, max(24rem, calc((100svh - 24rem) * ${
  VIEW_BOX.width / VIEW_BOX.height
})))`;

export function Hero() {
  const title = useRef<HTMLHeadingElement>(null);
  const canvas = useRef<HTMLCanvasElement>(null);
  const sketch = useRef<HTMLCanvasElement>(null);
  const [mode, setMode] = useState<Mode>("pending");

  // What the browser can do: decided on the client only.
  useEffect(() => {
    setMode("gpu" in navigator ? "ribbon" : "stroke");
  }, []);

  useEffect(() => {
    const box = title.current;
    const target = canvas.current;
    const under = sketch.current;
    if (mode !== "ribbon" || !box || !target || !under) {
      return;
    }
    let ribbon: Ribbon | null = null;
    let disposed = false;
    const motion = window.matchMedia("(prefers-reduced-motion: reduce)");

    const measure = (): RibbonLayout => {
      const frame = box.getBoundingClientRect();
      return {
        width: frame.width,
        height: frame.height,
        pixelRatio: Math.min(window.devicePixelRatio, 2),
        dark: document.documentElement.classList.contains("dark"),
        still: motion.matches,
      };
    };
    const update = () => ribbon?.update(measure());

    const resize = new ResizeObserver(update);
    const theme = new MutationObserver(update);
    (async () => {
      const { mountRibbon } = await import("@/hero/ribbon");
      if (disposed) {
        return;
      }
      const mounted = await mountRibbon(target, under, measure());
      if (disposed) {
        mounted.destroy();
        return;
      }
      ribbon = mounted;
      resize.observe(box);
      theme.observe(document.documentElement, {
        attributes: true,
        attributeFilter: ["class"],
      });
      motion.addEventListener("change", update);
    })().catch((error: unknown) => {
      // The title works without its ribbon.
      console.info("The ribbon is not running:", error);
      if (!disposed) {
        setMode("stroke");
      }
    });

    return () => {
      disposed = true;
      resize.disconnect();
      theme.disconnect();
      motion.removeEventListener("change", update);
      ribbon?.destroy();
    };
  }, [mode]);

  return (
    <main className="relative flex min-h-[36rem] flex-1 flex-col items-center justify-center gap-6 overflow-hidden px-6 py-16 text-center">
      <Link
        href="/docs/getting-started/migration"
        className="rounded-full border px-3 py-1 text-xs font-medium text-fd-muted-foreground transition-colors hover:bg-fd-accent hover:text-fd-accent-foreground"
      >
        Version 3 is out <span aria-hidden="true">→</span>
      </Link>
      <h1
        ref={title}
        className="relative"
        style={{
          aspectRatio: `${VIEW_BOX.width} / ${VIEW_BOX.height}`,
          width: titleWidth,
        }}
      >
        <span className="sr-only">React Native Skia</span>
        {mode === "ribbon" &&
          // The grid of the page, then the ribbon over it.
          [sketch, canvas].map((ref, i) => (
            <canvas
              key={i}
              ref={ref}
              aria-hidden="true"
              className="pointer-events-none absolute"
              style={bleed}
            />
          ))}
        {mode === "stroke" && <Stroke />}
      </h1>
      <p className="max-w-xl text-balance text-lg text-fd-muted-foreground">
        High performance 2D graphics for mobile, desktop, and web.
        <br />
        Powered by WebGPU.
      </p>
      <div className="flex flex-row flex-wrap justify-center gap-3">
        <Link
          href="/docs/getting-started/installation"
          className="rounded-full border border-transparent bg-fd-primary px-5 py-2 text-sm font-medium text-fd-primary-foreground"
        >
          Read the docs
        </Link>
        <a
          href={githubUrl}
          rel="noreferrer noopener"
          target="_blank"
          className="rounded-full border bg-fd-background px-5 py-2 text-sm font-medium"
        >
          GitHub
        </a>
      </div>
    </main>
  );
}

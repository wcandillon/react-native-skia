"use client";

import Link from "next/link";
import type { RefObject } from "react";
import { useEffect, useRef, useState } from "react";

import type { DrawLayers, Ribbon, RibbonLayout } from "@/hero/ribbon";
import { githubUrl } from "@/lib/layout.shared";

/**
 * The home page, with the ribbon of the skia-wasm site.
 *
 * - With WebGPU and HTML-in-Canvas, the content is drawn twice inside the
 *   canvas: what the ribbon passes over in one layer, what stays in front of
 *   it in the other (the word "Skia", the subtitle and the buttons). In each
 *   layer, the parts of the other one are transparent: they keep their place.
 *   The browser draws both layers into the textures of the ribbon whenever
 *   they change (the theme, a hover, the focus), and the front layer is the
 *   one that takes clicks, the focus and the screen reader.
 * - With WebGPU only, the ribbon is drawn alone behind the content.
 * - Without WebGPU, the content stays as it is.
 *
 * HTML-in-Canvas: https://github.com/WICG/html-in-canvas
 */

type Mode = "dom" | "background" | "woven";
type Part = "back" | "front";

// The parts of the API this page uses. The names before `content` and
// `drawElementImageToTexture` (`layoutsubtree`, `copyElementImageToTexture`)
// are still the only ones some browser builds know.
interface DrawableCanvas extends HTMLCanvasElement {
  onpaint: ((event: Event) => void) | null;
  requestPaint(): void;
  updateElementGeometry?(
    element: Element,
    options: { canvasTransform: DOMMatrixInit }
  ): void;
}
interface ElementQueue extends GPUQueue {
  drawElementImageToTexture?(
    source: { source: Element },
    destination: {
      texture: GPUTexture;
      size: [number, number];
      premultipliedAlpha: boolean;
    }
  ): void;
  copyElementImageToTexture?(
    source: { source: Element },
    destination: {
      destination: { texture: GPUTexture; premultipliedAlpha: boolean };
      width: number;
      height: number;
    }
  ): void;
}

const hasHtmlInCanvas = () =>
  "requestPaint" in HTMLCanvasElement.prototype &&
  typeof GPUQueue !== "undefined" &&
  ("drawElementImageToTexture" in GPUQueue.prototype ||
    "copyElementImageToTexture" in GPUQueue.prototype);

const drawElement = (
  queue: GPUQueue,
  element: Element,
  texture: GPUTexture
) => {
  const q = queue as ElementQueue;
  const size: [number, number] = [texture.width, texture.height];
  if (q.drawElementImageToTexture) {
    q.drawElementImageToTexture(
      { source: element },
      { texture, size, premultipliedAlpha: true }
    );
  } else {
    q.copyElementImageToTexture?.(
      { source: element },
      {
        destination: { texture, premultipliedAlpha: true },
        width: size[0],
        height: size[1],
      }
    );
  }
};

// Attributes React does not know: passed as they are.
const drawableCanvas = { content: "drawable", layoutsubtree: "" } as object;
const drawable = { drawable: "" } as object;

/**
 * The content of the hero. In a layer, the parts of the other layer are
 * transparent: the layout stays the same in both.
 */
const Content = ({ layer }: { layer?: Part }) => {
  const part = (of: Part) =>
    layer !== undefined && layer !== of ? "hero-ghost" : "";
  return (
    <>
      <p
        className={`rounded-full border px-3 py-1 text-xs font-medium text-fd-muted-foreground ${part("back")}`}
      >
        v3: powered by Skia Graphite
      </p>
      <h1
        className={`text-5xl font-bold tracking-tight sm:text-7xl ${part("back")}`}
      >
        React Native{" "}
        <span className={`text-fd-foreground ${part("front")}`}>Skia</span>
      </h1>
      <p
        className={`max-w-xl text-lg text-fd-muted-foreground ${part("front")}`}
      >
        High performance 2D graphics for React Native on iOS, Android, macOS,
        and the Web. Zero-copy interop with WebGPU, 3D scenes, and video and
        camera pipelines.
      </p>
      <div className="flex flex-row flex-wrap justify-center gap-3">
        <Link
          href="/docs/getting-started/installation"
          className={`rounded-full border border-transparent bg-fd-primary px-5 py-2 text-sm font-medium text-fd-primary-foreground ${part("front")}`}
        >
          Read the docs
        </Link>
        <a
          href={githubUrl}
          rel="noreferrer noopener"
          target="_blank"
          className={`rounded-full border bg-fd-background px-5 py-2 text-sm font-medium ${part("front")}`}
        >
          GitHub
        </a>
      </div>
    </>
  );
};

const column =
  "flex flex-col items-center justify-center gap-6 px-6 py-16 text-center";

const Layer = ({
  layer,
  layerRef,
  ...props
}: {
  "layer": Part;
  "layerRef": RefObject<HTMLDivElement | null>;
  "inert"?: boolean;
  "aria-hidden"?: boolean;
}) => (
  <div
    ref={layerRef}
    {...drawable}
    {...props}
    className={`${column} h-full w-full`}
  >
    <Content layer={layer} />
  </div>
);

export function Hero() {
  const stage = useRef<HTMLElement>(null);
  const canvas = useRef<HTMLCanvasElement>(null);
  const under = useRef<HTMLDivElement>(null);
  const over = useRef<HTMLDivElement>(null);
  const [mode, setMode] = useState<Mode>("dom");

  // What the browser can do: decided on the client only.
  useEffect(() => {
    if (!("gpu" in navigator)) {
      return;
    }
    setMode(hasHtmlInCanvas() ? "woven" : "background");
  }, []);

  useEffect(() => {
    const root = stage.current;
    const target = canvas.current as DrawableCanvas | null;
    if (mode === "dom" || !root || !target) {
      return;
    }
    let ribbon: Ribbon | null = null;
    let disposed = false;
    const motion = window.matchMedia("(prefers-reduced-motion: reduce)");

    const measure = (): RibbonLayout => {
      const frame = root.getBoundingClientRect();
      return {
        width: frame.width,
        height: frame.height,
        pixelRatio: Math.min(window.devicePixelRatio, 2),
        dark: document.documentElement.classList.contains("dark"),
        still: motion.matches,
      };
    };
    const update = () => ribbon?.update(measure());

    // The browser has a snapshot of the layers once it fires the first paint
    // event: they cannot be drawn before.
    let snapshots = false;
    // The layers, drawn where they are laid out: at the top left of the
    // canvas, the size of it. The front layer takes the clicks there.
    const drawLayers: DrawLayers | undefined =
      mode === "woven"
        ? (queue, back, front) => {
            if (!snapshots || !under.current || !over.current) {
              return;
            }
            drawElement(queue, under.current, back);
            drawElement(queue, over.current, front);
            target.updateElementGeometry?.(over.current, {
              canvasTransform: new DOMMatrix(),
            });
          }
        : undefined;

    const resize = new ResizeObserver(update);
    const theme = new MutationObserver(update);
    (async () => {
      const { mountRibbon } = await import("@/hero/ribbon");
      if (disposed) {
        return;
      }
      const mounted = await mountRibbon(target, measure(), drawLayers);
      if (disposed) {
        mounted.destroy();
        return;
      }
      ribbon = mounted;
      if (mode === "woven") {
        // The page changed: its layers are drawn again.
        target.onpaint = () => {
          snapshots = true;
          mounted.paint();
        };
        target.requestPaint();
      }
      resize.observe(root);
      theme.observe(document.documentElement, {
        attributes: true,
        attributeFilter: ["class"],
      });
      motion.addEventListener("change", update);
    })().catch((error: unknown) => {
      // The page works without its ribbon.
      console.info("The ribbon is not running:", error);
      if (!disposed) {
        setMode("dom");
      }
    });

    return () => {
      disposed = true;
      target.onpaint = null;
      resize.disconnect();
      theme.disconnect();
      motion.removeEventListener("change", update);
      ribbon?.destroy();
    };
  }, [mode]);

  return (
    <main
      ref={stage}
      className="relative flex min-h-[36rem] flex-1 flex-col overflow-hidden"
    >
      {mode === "woven" ? (
        <canvas
          ref={canvas}
          {...drawableCanvas}
          className="absolute inset-0 h-full w-full"
        >
          <Layer layer="back" layerRef={under} inert aria-hidden />
          <Layer layer="front" layerRef={over} />
        </canvas>
      ) : (
        <>
          {mode === "background" && (
            <canvas
              ref={canvas}
              aria-hidden="true"
              className="pointer-events-none absolute inset-0 h-full w-full"
            />
          )}
          <div className={`relative flex-1 ${column}`}>
            <Content />
          </div>
        </>
      )}
    </main>
  );
}

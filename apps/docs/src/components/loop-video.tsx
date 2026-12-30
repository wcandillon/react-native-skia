"use client";

import type { ReactNode } from "react";
import { useEffect, useRef, useState } from "react";

// next.config.ts inlines it: a plain src does not get the base path of the site.
const basePath = process.env.NEXT_PUBLIC_BASE_PATH ?? "";

interface LoopVideoProps {
  /** Name of the .mp4 and of its .jpg poster in public/videos. */
  name: string;
  /** What the video shows, for screen readers. */
  label: string;
  /** Pixel size of the video, which reserves its place in the page. */
  width?: number;
  height?: number;
  /** The caption under the video, if any. */
  children?: ReactNode;
}

/**
 * A silent video that loops while it is in view. Only the poster ships with
 * the page: the video is fetched when it first comes into view. It never plays
 * by itself for readers who prefer reduced motion. Ported from wcandillon.dev.
 */
export function LoopVideo({
  name,
  label,
  width = 1920,
  height = 1080,
  children,
}: LoopVideoProps) {
  const ref = useRef<HTMLVideoElement>(null);
  // Controls for the reader to start or pause it, also when the browser
  // refuses to play it (Low Power Mode on iOS).
  const [controls, setControls] = useState(false);

  useEffect(() => {
    const video = ref.current;
    if (!video) {
      return undefined;
    }
    if (window.matchMedia("(prefers-reduced-motion: reduce)").matches) {
      setControls(true);
      return undefined;
    }
    const observer = new IntersectionObserver(
      ([entry]) => {
        if (!entry.isIntersecting) {
          video.pause();
          return;
        }
        video.play().catch((e: unknown) => {
          if (e instanceof DOMException && e.name === "NotAllowedError") {
            setControls(true);
          }
        });
      },
      { threshold: 0.25 }
    );
    observer.observe(video);
    return () => observer.disconnect();
  }, []);

  const src = `${basePath}/videos/${name}`;
  return (
    <figure className="not-prose my-6 flex flex-col gap-3">
      <video
        ref={ref}
        className="h-auto w-full rounded-xl border bg-fd-muted"
        src={`${src}.mp4`}
        poster={`${src}.jpg`}
        width={width}
        height={height}
        aria-label={label}
        preload="none"
        controls={controls}
        onClick={() => setControls(true)}
        muted
        loop
        playsInline
      />
      {children && (
        <figcaption className="text-center text-sm text-fd-muted-foreground [&_a]:text-fd-foreground [&_a]:underline [&_a]:underline-offset-2">
          {children}
        </figcaption>
      )}
    </figure>
  );
}

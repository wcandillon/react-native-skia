import type { ReactNode } from "react";

interface YouTubeProps {
  /** Video id (e.g. "L-PNQi1nBSA") or a full YouTube URL. */
  video: string;
  /** Accessible title for the iframe. */
  title: string;
  /** Where playback starts, in seconds, e.g. at a chapter of the video. */
  start?: number;
  /** The caption under the video, if any. */
  children?: ReactNode;
}

/** The video id of a watch, share or embed URL, or a bare id as is. */
const videoId = (video: string) => {
  const match = video.match(
    /(?:youtube\.com\/(?:watch\?.*v=|embed\/|shorts\/)|youtu\.be\/)([\w-]{11})/
  );
  return match ? match[1] : video;
};

/**
 * A YouTube video in a page of the docs, from youtube-nocookie.com, which
 * sets no cookies until the video plays. Ported from wcandillon.dev.
 */
export function YouTube({ video, title, start, children }: YouTubeProps) {
  return (
    <figure className="not-prose my-6 flex flex-col gap-3">
      <div className="relative aspect-video w-full overflow-hidden rounded-xl bg-fd-muted">
        <iframe
          className="absolute inset-0 h-full w-full border-0"
          src={`https://www.youtube-nocookie.com/embed/${videoId(video)}${
            start ? `?start=${start}` : ""
          }`}
          title={title}
          loading="lazy"
          allow="accelerometer; autoplay; clipboard-write; encrypted-media; gyroscope; picture-in-picture; web-share"
          allowFullScreen
        />
      </div>
      {children && (
        <figcaption className="text-center text-sm text-fd-muted-foreground [&_a]:text-fd-foreground [&_a]:underline [&_a]:underline-offset-2">
          {children}
        </figcaption>
      )}
    </figure>
  );
}

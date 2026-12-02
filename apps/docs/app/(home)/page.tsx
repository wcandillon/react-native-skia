import Link from "next/link";

export default function HomePage() {
  return (
    <main className="flex flex-1 flex-col items-center justify-center gap-8 px-6 py-16 text-center">
      <div>
        <h1 className="text-4xl font-semibold tracking-tight sm:text-5xl">
          React Native Skia
        </h1>
        <p className="mt-4 text-lg text-fd-muted-foreground">
          High Performance 2D Graphics
        </p>
      </div>
      <Link
        href="/docs/getting-started/installation"
        className="rounded-full bg-fd-primary px-6 py-3 font-medium text-fd-primary-foreground"
      >
        Documentation
      </Link>
      <iframe
        className="aspect-video w-full max-w-2xl rounded-xl"
        src="https://www.youtube.com/embed/EHxEX78alZE"
        title="YouTube video player"
        allow="accelerometer; autoplay; clipboard-write; encrypted-media; gyroscope; picture-in-picture"
        allowFullScreen
      />
      <footer className="text-sm text-fd-muted-foreground">
        Copyright © 2026-present William Candillon. Copyright © 2021-2026
        Shopify Inc.
      </footer>
    </main>
  );
}

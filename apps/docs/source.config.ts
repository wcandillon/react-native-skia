import path from "node:path";
import { fileURLToPath } from "node:url";

import { rehypeCodeDefaultOptions } from "fumadocs-core/mdx-plugins";
import { pageSchema } from "fumadocs-core/source/schema";
import { defineConfig, defineDocs } from "fumadocs-mdx/config";
import { transformerTwoslash } from "fumadocs-twoslash";
import { z } from "zod";

import { remarkPublicImages } from "./src/mdx/remark-public-images";

export const docs = defineDocs({
  dir: "content/docs",
  docs: {
    schema: pageSchema.extend({
      // The URL of the page, which does not follow the file path: the files
      // are grouped as in the sidebar, the URLs are the ones of the Docusaurus
      // site.
      slug: z.string(),
      // The label of the page in the sidebar, when shorter than its title.
      sidebarLabel: z.string().optional(),
    }),
    // The Markdown of the pages, for agents: see src/lib/markdown.ts.
    postprocess: { includeProcessedMarkdown: { headingIds: false } },
  },
});

export default defineConfig({
  mdxOptions: {
    remarkPlugins: [remarkPublicImages],
    rehypeCodeOptions: {
      ...rehypeCodeDefaultOptions,
      themes: {
        light: "github-light",
        dark: "github-dark",
      },
      transformers: [
        ...(rehypeCodeDefaultOptions.transformers ?? []),
        // Type checks every ```tsx twoslash block: a type error fails the build.
        transformerTwoslash({
          twoslashOptions: {
            // fumadocs-mdx runs this file from .source/: the samples resolve
            // their imports from this app. Without a trailing slash: twoslash
            // reports only the diagnostics of a file named exactly
            // `${vfsRoot}/index.tsx`, and TypeScript normalizes the "//" of
            // a trailing slash away, which silently drops every type error.
            vfsRoot: path.resolve(
              fileURLToPath(new URL("..", import.meta.url))
            ),
            compilerOptions: {
              target: 99 /* ESNext */,
              jsx: 4 /* react-jsx */,
              esModuleInterop: true,
              // Passed programmatically, `lib` needs full file names, not the
              // tsconfig.json shorthand ("dom" → "lib.dom.d.ts").
              lib: ["lib.dom.d.ts", "lib.dom.iterable.d.ts", "lib.esnext.d.ts"],
              types: ["node"],
            },
          },
        }),
      ],
    },
  },
});

import { createMDX } from "fumadocs-mdx/next";
import type { NextConfig } from "next";

import { basePath } from "./src/lib/base-path";

const withMDX = createMDX();

const config: NextConfig = {
  // A static site for GitHub Pages.
  output: "export",
  basePath,
  // docs/foo/index.html, as Docusaurus wrote it: GitHub Pages serves both
  // /docs/foo and /docs/foo/, so the URLs of the Docusaurus site still work.
  trailingSlash: true,
  // The search client builds the URL of the static index from it: basePath is
  // not inlined in client bundles.
  env: {
    NEXT_PUBLIC_BASE_PATH: basePath,
  },
  images: { unoptimized: true },
};

export default withMDX(config);

import { loader } from "fumadocs-core/source";
import { slugsFromData, slugsPlugin } from "fumadocs-core/source/plugins/slugs";

import { docs } from "collections/server";

export const source = loader({
  baseUrl: "/docs",
  source: docs.toFumadocsSource(),
  // The URL of a page comes from the slug of its frontmatter, not its path.
  plugins: [slugsPlugin(slugsFromData("slug"))],
  pageTree: {
    transformers: [
      {
        file(node, file) {
          if (!file) {
            return node;
          }
          const page = this.storage.read(file);
          if (page?.format === "page" && page.data.sidebarLabel) {
            return { ...node, name: page.data.sidebarLabel };
          }
          return node;
        },
      },
    ],
  },
});

import { flattenTree } from "fumadocs-core/page-tree";

import { markdown } from "@/lib/markdown";
import { source } from "@/lib/source";

export const dynamic = "force-static";

/** Every page of the documentation, in the order of the sidebar. */
export async function GET() {
  const pages = flattenTree(source.pageTree.children).flatMap(
    (node) => source.getNodePage(node) ?? []
  );
  const articles = await Promise.all(pages.map(markdown));
  return new Response(articles.join("\n---\n\n"));
}

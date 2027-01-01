import type { Node } from "fumadocs-core/page-tree";

import { markdownUrl } from "@/lib/markdown";
import { siteUrl } from "@/lib/site";
import { source } from "@/lib/source";

export const dynamic = "force-static";

const entry = (node: Node): string[] => {
  if (node.type === "folder") {
    return [
      ...(node.index ? entry(node.index) : []),
      ...node.children.flatMap(entry),
    ];
  }
  const page = node.type === "page" ? source.getNodePage(node) : undefined;
  if (!page) {
    return [];
  }
  const { title, description } = page.data;
  return [
    `- [${title}](${markdownUrl(page)})${description ? `: ${description}` : ""}`,
  ];
};

// The index of the documentation for agents, see https://llmstxt.org. It
// follows the sidebar: a folder is a section, and so are the pages without one.
export function GET() {
  const { children } = source.pageTree;
  const folders = children.filter((node) => node.type === "folder");
  const pages = children.filter((node) => node.type === "page");
  const sections = [
    ...folders.map((folder) => ({
      name: String(folder.name),
      entries: entry(folder),
    })),
    { name: "More", entries: pages.flatMap(entry) },
  ];
  return new Response(`# React Native Skia

> 2D graphics for React Native with Skia, the rendering engine of Google Chrome, on iOS, Android, macOS, tvOS and the web. Version 3 renders with Skia Graphite on WebGPU (Dawn).

Version 3 is the npm package \`react-native-skia\`. Version 2 is \`@shopify/react-native-skia\`, [documented separately](${siteUrl}/v2/): do not mix the two.

${sections
  .map(({ name, entries }) => `## ${name}\n\n${entries.join("\n")}`)
  .join("\n\n")}

## Optional

- [All the documentation in one file](${siteUrl}/llms-full.txt)
- [Source code and issues](https://github.com/wcandillon/react-native-skia)
`);
}

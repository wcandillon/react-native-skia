import { existsSync } from "node:fs";
import path from "node:path";

import { basePath } from "../lib/base-path";

// The pages show the images of public/ with JSX tags, which keep their
// display size: <img src="/img/box/box-shadow.png" width="256" height="256" />.
// Fumadocs only processes Markdown images, so this plugin does for the JSX
// tags what the require() calls did in Docusaurus: the build fails if the
// image is missing, and the source gets the base path of the deploy.

interface Node {
  type: string;
  name?: string | null;
  attributes?: { type: string; name?: string; value?: unknown }[];
  children?: Node[];
}

const publicDir = path.join(process.cwd(), "public");
const tags = new Set(["img", "source", "video"]);

const visit = (node: Node, file: string) => {
  if (
    (node.type === "mdxJsxFlowElement" || node.type === "mdxJsxTextElement") &&
    node.name &&
    tags.has(node.name)
  ) {
    for (const attribute of node.attributes ?? []) {
      const { value } = attribute;
      if (
        attribute.type !== "mdxJsxAttribute" ||
        attribute.name !== "src" ||
        typeof value !== "string" ||
        !value.startsWith("/") ||
        value.startsWith("//")
      ) {
        continue;
      }
      if (!existsSync(path.join(publicDir, value))) {
        throw new Error(`${file}: ${value} is not in public/`);
      }
      attribute.value = `${basePath}${value}`;
    }
  }
  node.children?.forEach((child) => visit(child, file));
};

export const remarkPublicImages = () => (tree: Node, file: { path?: string }) =>
  visit(tree, file.path ?? "");

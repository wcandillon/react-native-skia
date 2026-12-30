import type { InferPageType } from "fumadocs-core/source";

import { basePath } from "./base-path";
import { siteUrl } from "./site";
import type { source } from "./source";

type Page = InferPageType<typeof source>;

export const markdownUrl = (page: Page) => `${siteUrl}${page.url}/index.md`;

/** What a code sample shows: the lines above the cut only serve the type checker. */
const cleanSample = (fence: string) =>
  fence
    .replace(/^(\s*```\w+) twoslash\b/, "$1")
    .replace(/(^\s*```[^\n]*\n)[\s\S]*?\/\/ ---cut---[^\n]*\n/, "$1");

const cleanProse = (text: string, page: Page) =>
  text
    // The links work outside of the site, and stay in Markdown.
    .replace(
      /\]\((\/docs\/[^)#\s]*)?(#[^)\s]+)?\)/g,
      (link, path?: string, hash = "") =>
        path || hash
          ? `](${siteUrl}${(path ?? page.url).replace(/\/$/, "")}/index.md${hash})`
          : link
    )
    // The images have the base path of the deploy already.
    .replace(
      /(src="|\]\()(\/(?!\/)[^")\s]*)/g,
      (_, before: string, src: string) =>
        `${before}${siteUrl}${src.startsWith(`${basePath}/`) ? src.slice(basePath.length) : src}`
    )
    // A button that copies a prompt is the prompt.
    .replace(/<CopyPrompt\s+prompt="([^"]*)"\s*\/>/g, "> $1")
    // A video is what its label says.
    .replace(
      /<LoopVideo[^>]*?\slabel="([^"]*)"[^>]*>\s*([\s\S]*?)\s*<\/LoopVideo>/g,
      (_, label: string, caption: string) =>
        `> Video: ${caption}\n>\n> ${label}.`
    )
    .replace(
      /<YouTube[^>]*?\svideo="([^"]*)"[^>]*?(?:\/>|>[\s\S]*?<\/YouTube>)/g,
      (_, video: string) =>
        `[Video](${video.startsWith("http") ? video : `https://www.youtube.com/watch?v=${video}`})`
    );

/** A page of the documentation as Markdown, for agents. */
export const markdown = async (page: Page) => {
  const { title, description } = page.data;
  const content = await page.data.getText("processed");
  const body = content
    // The samples are at the odd indices.
    .split(/(^[ \t]*```[\s\S]*?^[ \t]*```[ \t]*$)/m)
    .map((part, i) => (i % 2 ? cleanSample(part) : cleanProse(part, page)))
    .join("");
  return [
    `# ${title}`,
    description,
    `[Read on the web](${siteUrl}${page.url}/)`,
    body.trim(),
  ]
    .filter(Boolean)
    .join("\n\n")
    .concat("\n");
};

export const markdownResponse = async (page: Page) =>
  new Response(await markdown(page), {
    headers: { "Content-Type": "text/markdown; charset=utf-8" },
  });

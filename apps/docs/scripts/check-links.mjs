// Checks the links of the static export (out/), as Docusaurus did with
// onBrokenLinks and onBrokenAnchors: every link to a page of the site must
// reach an exported page, and every #anchor an element with that id.
// Run after `yarn build` (`yarn test` does both through turbo).
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { join, relative } from "node:path";

const outDir = new URL("../out", import.meta.url).pathname;
const basePath = "/react-native-skia";

if (!existsSync(outDir)) {
  console.error("out/ is missing: run `yarn build` first.");
  process.exit(1);
}

const walk = (dir) =>
  readdirSync(dir, { withFileTypes: true }).flatMap((entry) =>
    entry.isDirectory()
      ? walk(join(dir, entry.name))
      : entry.name.endsWith(".html")
        ? [join(dir, entry.name)]
        : []
  );

const decode = (value) =>
  value
    .replace(/&amp;/g, "&")
    .replace(/&quot;/g, '"')
    .replace(/&#x27;|&#39;/g, "'")
    .replace(/&lt;/g, "<")
    .replace(/&gt;/g, ">");

const ids = new Map();
const idsOf = (file) => {
  if (!ids.has(file)) {
    const html = readFileSync(file, "utf8");
    ids.set(
      file,
      new Set([...html.matchAll(/\sid="([^"]+)"/g)].map((m) => decode(m[1])))
    );
  }
  return ids.get(file);
};

// The page a path of the site is exported to, if any.
const pageOf = (path) => {
  const clean = path.startsWith(basePath) ? path.slice(basePath.length) : path;
  const trimmed = clean.replace(/\/$/, "");
  return [join(outDir, trimmed, "index.html"), join(outDir, `${trimmed}.html`)].find(
    existsSync
  );
};

const errors = [];
let checked = 0;
for (const file of walk(outDir)) {
  const page = `/${relative(outDir, file)}`;
  if (page.startsWith("/v2/")) {
    continue;
  }
  const html = readFileSync(file, "utf8");
  for (const [, href] of html.matchAll(/<a\s[^>]*href="([^"]+)"/g)) {
    const url = decode(href);
    if (!url.startsWith("/") && !url.startsWith("#")) {
      continue;
    }
    if (url.startsWith("//") || url.startsWith(`${basePath}/v2/`)) {
      continue;
    }
    checked++;
    const [path, anchor] = url.split("#");
    const target = path ? pageOf(path) : file;
    if (!target) {
      errors.push(`${page}: ${url} is not a page of the site`);
    } else if (anchor && !idsOf(target).has(decodeURIComponent(anchor))) {
      errors.push(`${page}: ${url} has no #${anchor}`);
    }
  }
}

// The same for what agents read: the index, the Markdown pages and the sitemap.
const origin = "https://wcandillon.github.io";
for (const name of ["llms.txt", "llms-full.txt", "sitemap.xml"]) {
  const file = join(outDir, name);
  if (!existsSync(file)) {
    errors.push(`/${name} is missing`);
    continue;
  }
  const text = readFileSync(file, "utf8");
  for (const [, url] of text.matchAll(/(?:\]\(|<loc>|src=")(https:[^)<"\s]+)/g)) {
    if (!url.startsWith(`${origin}${basePath}/`) || url.includes(`${basePath}/v2/`)) {
      continue;
    }
    checked++;
    const [path, anchor] = url.slice(origin.length + basePath.length).split("#");
    const target = join(outDir, decodeURIComponent(path));
    const html = pageOf(path.replace(/index\.md$/, ""));
    if (!existsSync(target)) {
      errors.push(`/${name}: ${url} is not a file of the site`);
    } else if (anchor && !(html && idsOf(html).has(decodeURIComponent(anchor)))) {
      errors.push(`/${name}: ${url} has no #${anchor}`);
    }
  }
}

if (errors.length > 0) {
  console.error([...new Set(errors)].join("\n"));
  console.error(`\n${errors.length} broken links`);
  process.exit(1);
}
console.log(`${checked} links checked`);

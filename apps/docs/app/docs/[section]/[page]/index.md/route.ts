import { notFound } from "next/navigation";

import { markdownResponse } from "@/lib/markdown";
import { source } from "@/lib/source";

export const dynamic = "force-static";

export const generateStaticParams = () =>
  source
    .getPages()
    .filter(({ slugs }) => slugs.length === 2)
    .map(({ slugs: [section, page] }) => ({ section, page }));

export async function GET(
  _request: Request,
  context: RouteContext<"/docs/[section]/[page]/index.md">
) {
  const { section, page: slug } = await context.params;
  const page = source.getPage([section, slug]);
  if (!page) {
    notFound();
  }
  return markdownResponse(page);
}

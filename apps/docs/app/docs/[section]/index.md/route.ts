import { notFound } from "next/navigation";

import { markdownResponse } from "@/lib/markdown";
import { source } from "@/lib/source";

export const dynamic = "force-static";

export const generateStaticParams = () =>
  source
    .getPages()
    .filter(({ slugs }) => slugs.length === 1)
    .map(({ slugs: [section] }) => ({ section }));

export async function GET(
  _request: Request,
  context: RouteContext<"/docs/[section]/index.md">
) {
  const { section } = await context.params;
  const page = source.getPage([section]);
  if (!page) {
    notFound();
  }
  return markdownResponse(page);
}

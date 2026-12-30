import { createRelativeLink } from "fumadocs-ui/mdx";
import {
  DocsBody,
  DocsDescription,
  DocsPage,
  DocsTitle,
} from "fumadocs-ui/page";
import type { Metadata } from "next";
import { notFound, redirect } from "next/navigation";

import { getMDXComponents } from "@/components/mdx";
import { basePath } from "@/lib/base-path";
import { source } from "@/lib/source";

export default async function Page(props: PageProps<"/docs/[[...slug]]">) {
  const params = await props.params;
  if (!params.slug?.length) {
    redirect("/docs/getting-started/installation");
  }
  const page = source.getPage(params.slug);
  if (!page) {
    notFound();
  }
  const MDX = page.data.body;
  return (
    <DocsPage
      toc={page.data.toc}
      full={page.data.full}
      editOnGithub={{
        owner: "wcandillon",
        repo: "react-native-skia",
        sha: "main",
        path: `apps/docs/content/docs/${page.path}`,
      }}
    >
      <link rel="describedby" href={`${basePath}/llms.txt`} />
      <link
        rel="alternate"
        type="text/markdown"
        href={`${basePath}${page.url}/index.md`}
      />
      <DocsTitle>{page.data.title}</DocsTitle>
      <DocsDescription>{page.data.description}</DocsDescription>
      <DocsBody>
        <MDX
          components={getMDXComponents({
            a: createRelativeLink(source, page),
          })}
        />
      </DocsBody>
    </DocsPage>
  );
}

export function generateStaticParams() {
  return [{ slug: [] }, ...source.generateParams()];
}

export async function generateMetadata(
  props: PageProps<"/docs/[[...slug]]">
): Promise<Metadata> {
  const params = await props.params;
  const page = source.getPage(params.slug);
  if (!page) {
    notFound();
  }
  return {
    title: page.data.title,
    description: page.data.description,
  };
}

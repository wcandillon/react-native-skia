import * as Twoslash from "fumadocs-twoslash/ui";
import defaultComponents from "fumadocs-ui/mdx";
import type { MDXComponents } from "mdx/types";

import { LoopVideo } from "@/components/loop-video";
import { YouTube } from "@/components/youtube";

export function getMDXComponents(components?: MDXComponents): MDXComponents {
  return {
    ...defaultComponents,
    ...Twoslash,
    LoopVideo,
    YouTube,
    ...components,
  };
}

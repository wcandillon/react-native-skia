import { flexsearchFromSource } from "fumadocs-core/search/flexsearch";

import { source } from "@/lib/source";

// A static index, written at build time: GitHub Pages has no server.
export const revalidate = false;
export const { staticGET: GET } = flexsearchFromSource(source);

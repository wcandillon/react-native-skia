// The site is served from wcandillon.github.io/react-native-skia, so the
// GitHub Pages build (GITHUB_PAGES=true) prefixes every URL with this base path.
// It resolves to "" in client bundles: GITHUB_PAGES is not a NEXT_PUBLIC_*
// variable. Client code gets NEXT_PUBLIC_BASE_PATH instead (next.config.ts),
// and Next's <Link> applies the base path by itself.
export const basePath =
  process.env.GITHUB_PAGES === "true" && process.env.NODE_ENV === "production"
    ? "/react-native-skia"
    : "";

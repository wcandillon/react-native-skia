# Documentation

The React Native Skia documentation, built with [Fumadocs](https://fumadocs.dev) on Next.js and exported as a static site for GitHub Pages.

- `content/docs`: the pages. The files are grouped as in the sidebar (`meta.json`); the URL of a page is the `slug` of its frontmatter.
- `public/img`: the images of the pages. Many are written by the test suite of `packages/skia` (`docPath()`).

```sh
yarn dev     # local server on http://localhost:3000
yarn build   # static export to out/
yarn test    # checks the links and #anchors of out/
```

`yarn build` type checks every ` ```tsx twoslash ` code block, and fails on a type error. From the root, `yarn test` runs both.

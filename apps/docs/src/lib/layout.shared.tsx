import type { BaseLayoutProps } from "fumadocs-ui/layouts/shared";
import Image from "next/image";

import logo from "../../public/img/logo.png";

export const githubUrl = "https://github.com/wcandillon/react-native-skia";

export function baseOptions(): BaseLayoutProps {
  return {
    nav: {
      title: (
        <>
          <Image src={logo} alt="" width={24} height={24} />
          React Native Skia
        </>
      ),
      url: "/",
    },
    githubUrl,
    links: [
      {
        text: "Docs",
        url: "/docs/getting-started/installation",
        active: "nested-url",
      },
      {
        // The frozen v2 build, deployed from the docs-v2 branch. A plain
        // <a>: it is not a page of this app, so Next must not route it.
        text: "v2",
        url: "https://wcandillon.github.io/react-native-skia/v2/",
        external: true,
      },
    ],
  };
}

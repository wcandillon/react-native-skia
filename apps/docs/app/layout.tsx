import "./global.css";
import { Banner } from "fumadocs-ui/components/banner";
import { RootProvider } from "fumadocs-ui/provider/next";
import type { Metadata } from "next";
import Link from "next/link";
import type { ReactNode } from "react";

import DocsSearchDialog from "@/components/search";

export const metadata: Metadata = {
  title: {
    template: "%s | React Native Skia",
    default: "React Native Skia",
  },
  description: "High Performance 2D Graphics",
};

export default function Layout({ children }: { children: ReactNode }) {
  return (
    <html lang="en" suppressHydrationWarning>
      <body className="flex min-h-screen flex-col">
        <RootProvider search={{ SearchDialog: DocsSearchDialog }}>
          <Banner id="v3">
            <span>
              React Native Skia v3 is out, powered by Skia Graphite. Read the{" "}
              <Link
                href="/docs/getting-started/migration"
                className="underline"
              >
                migration guide
              </Link>
              , or go to the{" "}
              <a
                href="https://wcandillon.github.io/react-native-skia/v2/"
                className="underline"
              >
                v2 documentation
              </a>
              .
            </span>
          </Banner>
          {children}
        </RootProvider>
      </body>
    </html>
  );
}

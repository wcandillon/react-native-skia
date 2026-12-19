"use client";

import { useFlexsearchStatic } from "fumadocs-core/search/client/flexsearch-static";
import {
  SearchDialog,
  SearchDialogClose,
  SearchDialogContent,
  SearchDialogFooter,
  SearchDialogHeader,
  SearchDialogIcon,
  SearchDialogInput,
  SearchDialogList,
  SearchDialogOverlay,
  type SharedProps,
} from "fumadocs-ui/components/dialog/search";

export default function DocsSearchDialog(props: SharedProps) {
  const search = useFlexsearchStatic({
    // The static index is at the root of the site by default: the GitHub
    // Pages deploy is under a base path.
    from: `${process.env.NEXT_PUBLIC_BASE_PATH ?? ""}/api/search`,
  });
  return (
    <SearchDialog {...search} {...props}>
      <SearchDialogOverlay />
      <SearchDialogContent>
        <SearchDialogHeader>
          <SearchDialogIcon />
          <SearchDialogInput />
          <SearchDialogClose />
        </SearchDialogHeader>
        <SearchDialogList />
        <SearchDialogFooter />
      </SearchDialogContent>
    </SearchDialog>
  );
}

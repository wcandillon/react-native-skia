import React from "react";

import type { ArcProps } from "../../../dom/types";
import type { SkiaProps } from "../../processors";

export const Arc = (props: SkiaProps<ArcProps>) => {
  return <skArc {...props} />;
};

import React from "react";

import { checkImage } from "../../../__tests__/setup";
import { Arc } from "../../components";
import { surface } from "../setup";

describe("Arc", () => {
  it("Should draw the same arc as a path", async () => {
    const { width } = surface;
    const image = await surface.draw(
      <Arc
        x={0}
        y={0}
        width={width}
        height={width}
        startAngle={45}
        sweepAngle={270}
        color="lightblue"
      />
    );
    await checkImage(image, "snapshots/paths/arc.png");
  });

  it("Should draw a wedge counterclockwise", async () => {
    const { width } = surface;
    const image = await surface.draw(
      <Arc
        rect={{ x: 0, y: 0, width, height: width }}
        startAngle={315}
        sweepAngle={-270}
        useCenter
        color="lightblue"
      />
    );
    await checkImage(image, "snapshots/drawings/wedge.png");
  });
});

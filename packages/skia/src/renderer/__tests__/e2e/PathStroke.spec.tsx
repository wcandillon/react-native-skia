/* eslint-disable camelcase */
import React from "react";

import { checkImage } from "../../../__tests__/setup";
import { StrokeCap, StrokeJoin } from "../../../skia/types";
import { Fill, Path } from "../../components";
import { importSkia, surface } from "../setup";

// Every option of StrokeOpts, as <Path stroke> and as Skia.Path.Stroke.
describe("Path stroke options", () => {
  it("should have a default width", async () => {
    const result = await surface.eval((Skia) => {
      const line = Skia.PathBuilder.Make().moveTo(0, 10).lineTo(20, 10).build();
      return [undefined, {}, { cap: 2 }].map((options) => {
        const bounds = Skia.Path.Stroke(line, options)?.computeTightBounds();
        return bounds ? [bounds.width, bounds.height] : null;
      });
    });
    expect(result).toEqual([
      [20, 1],
      [20, 1],
      [21, 1],
    ]);
  });

  // The paint ignores such a width and keeps a hairline, which has no
  // outline: <Path stroke> then draws the path as it is.
  it("should not stroke with an invalid width", async () => {
    const result = await surface.eval((Skia) => {
      const line = Skia.PathBuilder.Make().moveTo(0, 10).lineTo(20, 10).build();
      return [0, -5, NaN].map(
        (width) => Skia.Path.Stroke(line, { width }) === null
      );
    });
    expect(result).toEqual([true, true, true]);
  });

  it.each([
    ["miter-limit", { width: 40, miter_limit: 1 }],
    [
      "join-and-cap",
      { width: 40, join: StrokeJoin.Round, cap: StrokeCap.Square },
    ],
  ])("should be the same on a <Path> (%s)", async (name, stroke) => {
    const { Skia } = importSkia();
    const { width: s } = surface;
    const path = Skia.PathBuilder.Make()
      .moveTo(0.25 * s, 0.75 * s)
      .lineTo(0.5 * s, 0.25 * s)
      .lineTo(0.75 * s, 0.75 * s)
      .build();
    let image = await surface.draw(
      <>
        <Fill color="white" />
        <Path path={Skia.Path.Stroke(path, stroke)!} color="black" />
      </>
    );
    await checkImage(image, `snapshots/paths/stroke-${name}.png`);
    image = await surface.draw(
      <>
        <Fill color="white" />
        <Path path={path} stroke={stroke} color="black" />
      </>
    );
    await checkImage(image, `snapshots/paths/stroke-${name}.png`);
  });
});

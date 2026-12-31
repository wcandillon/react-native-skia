import React from "react";

import { importSkia } from "../../renderer/__tests__/setup";
import { SkiaSGRoot } from "../Reconciler";

describe("SkiaSGRoot", () => {
  it("commits and records the scene before renderSync returns", async () => {
    const { Skia } = importSkia();
    const root = new SkiaSGRoot(Skia);
    const { container } = root as unknown as {
      container: { redraw: () => void };
    };
    const redraw = jest.spyOn(container, "redraw");
    const scene = () => root.sg.children.map(({ props }) => props);
    root.renderSync(<skCircle r={5} color="red" />);
    expect(scene()).toMatchObject([{ color: "red" }]);
    expect(redraw).toHaveBeenCalledTimes(1);
    const element = <skCircle r={5} color="blue" />;
    root.renderSync(element);
    expect(scene()).toMatchObject([{ color: "blue" }]);
    expect(redraw).toHaveBeenCalledTimes(2);
    // The same element again is recorded too, as render() does.
    root.renderSync(element);
    expect(redraw).toHaveBeenCalledTimes(3);
    await root.unmount();
  });
});

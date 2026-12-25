import React from "react";

import { importSkia, surface } from "../setup";
import { docPath, checkImage } from "../../../__tests__/setup";
import {
  Blend,
  ColorShader,
  Fill,
  Group,
  LinearGradient,
  RadialGradient,
} from "../../components";

describe("Test Blending", () => {
  it("should display a linear gradient", async () => {
    const { width, height } = surface;
    const image = await surface.draw(
      <Group>
        <LinearGradient
          colors={["cyan", "magenta", "yellow"]}
          start={{ x: 0, y: 0 }}
          end={{ x: width, y: height }}
        />
        <Fill />
      </Group>
    );
    await checkImage(image, "snapshots/runtime-effects/linear-gradient.png");
  });

  it("should display a color", async () => {
    const image = await surface.draw(
      <Fill>
        <ColorShader color="lightblue" />
      </Fill>
    );
    await checkImage(image, docPath("shaders/color.png"));
  });

  it("should blend cyan/magenta/yellow to black (multiply)", async () => {
    const { vec } = importSkia();
    const { width } = surface;
    const r = width / 2;
    const c = vec(r, r);
    const image = await surface.draw(
      <Fill>
        <Blend mode="multiply">
          <RadialGradient r={r} c={c} colors={["cyan", "magenta"]} />
          <RadialGradient r={r} c={c} colors={["magenta", "yellow"]} />
          <RadialGradient r={r} c={c} colors={["yellow", "cyan"]} />
        </Blend>
      </Fill>
    );
    await checkImage(image, "snapshots/runtime-effects/blend-multiply.png");
  });

  it("should blend using color burn", async () => {
    const { vec } = importSkia();
    const { width } = surface;
    const r = width / 2;
    const c = vec(r, r);
    let image = await surface.draw(
      <Fill>
        <Blend mode="colorBurn">
          <RadialGradient r={r} c={c} colors={["magenta", "yellow"]} />
          <RadialGradient r={r} c={c} colors={["magenta", "yellow"]} />
          <RadialGradient r={r} c={c} colors={["yellow", "cyan"]} />
        </Blend>
      </Fill>
    );
    await checkImage(image, "snapshots/runtime-effects/blend-color-burn.png", {
      maxPixelDiff: 324,
    });
    image = await surface.draw(
      <Fill>
        <Blend mode="colorBurn">
          <RadialGradient r={r} c={c} colors={["yellow", "cyan"]} />
          <RadialGradient r={r} c={c} colors={["magenta", "yellow"]} />
          <RadialGradient r={r} c={c} colors={["magenta", "yellow"]} />
        </Blend>
      </Fill>
    );
    await checkImage(image, "snapshots/runtime-effects/blend-color-burn2.png", {
      maxPixelDiff: 324,
    });
  });

  it("should reject the custom blend modes where Skia has none", async () => {
    const result = await surface.eval((Skia) => {
      const plusLighter = 1002;
      const color = Skia.Color("red");
      const shader = Skia.Shader.MakeColor(color);
      const filter = Skia.ImageFilter.MakeOffset(1, 1, null);
      return [
        () => Skia.Shader.MakeBlend(plusLighter, shader, shader),
        () => Skia.ColorFilter.MakeBlend(color, plusLighter),
        () => Skia.ImageFilter.MakeBlend(plusLighter, filter, filter),
      ].map((makeBlend) => {
        try {
          makeBlend();
          return "accepted";
        } catch (e) {
          return "rejected";
        }
      });
    });
    expect(result).toEqual(["rejected", "rejected", "rejected"]);
  });

  it("should blend using multiply", async () => {
    const { vec } = importSkia();
    const { width } = surface;
    const r = width / 2;
    const c = vec(r, r);
    let image = await surface.draw(
      <Fill>
        <Blend mode="colorBurn">
          <RadialGradient r={r} c={c} colors={["yellow", "cyan"]} />
          <RadialGradient r={r} c={c} colors={["cyan", "magenta"]} />
          <RadialGradient r={r} c={c} colors={["magenta", "yellow"]} />
        </Blend>
      </Fill>
    );
    await checkImage(image, "snapshots/runtime-effects/blend-color-burn3.png");
    image = await surface.draw(
      <Fill>
        <Blend mode="colorBurn">
          <RadialGradient r={r} c={c} colors={["yellow", "cyan"]} />
          <Blend mode="colorBurn">
            <RadialGradient r={r} c={c} colors={["cyan", "magenta"]} />
            <RadialGradient r={r} c={c} colors={["magenta", "yellow"]} />
          </Blend>
        </Blend>
      </Fill>
    );
    await checkImage(image, "snapshots/runtime-effects/blend-color-burn3.png");
  });

  // Expected failure: a fix was proposed in #4608.
  it.failing(
    "should blend the children of a nested blend with their own mode",
    async () => {
      const { vec } = importSkia();
      const { width } = surface;
      const r = width / 2;
      const c = vec(r, r);
      // Multiply is commutative: the nested blend gives the same result whether
      // it comes before or after its sibling.
      let image = await surface.draw(
        <Fill>
          <Blend mode="multiply">
            <Blend mode="screen">
              <RadialGradient r={r} c={c} colors={["red", "black"]} />
              <RadialGradient r={r} c={c} colors={["black", "blue"]} />
            </Blend>
            <RadialGradient r={r} c={c} colors={["cyan", "magenta"]} />
          </Blend>
        </Fill>
      );
      await checkImage(image, "snapshots/runtime-effects/blend-nested.png");
      image = await surface.draw(
        <Fill>
          <Blend mode="multiply">
            <RadialGradient r={r} c={c} colors={["cyan", "magenta"]} />
            <Blend mode="screen">
              <RadialGradient r={r} c={c} colors={["red", "black"]} />
              <RadialGradient r={r} c={c} colors={["black", "blue"]} />
            </Blend>
          </Blend>
        </Fill>
      );
      await checkImage(image, "snapshots/runtime-effects/blend-nested.png");
    }
  );
});

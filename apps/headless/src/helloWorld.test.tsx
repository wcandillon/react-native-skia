import React from "react";
import { getSkiaExports, Group, Circle, drawOffscreen } from "react-native-skia/src/headless";
import { loadSkia } from "./loadSkia";

describe("Test Skia", () => {
  beforeEach(async () => {
    await loadSkia();
  });

  it("should properly load Skia", async () => {
    const { Skia } = getSkiaExports();
    expect(Skia).toBeDefined();
  });

  it("Simple test", async () => {
    const { Skia } = getSkiaExports();
    const width = 256;
	  const height = 256;
    const surface = Skia.Surface.MakeOffscreen(width, height)!;
    expect(surface).toBeDefined();
	  const size = 60;
	  const r = size * 0.33;

	  const image = await drawOffscreen(
		  surface,
      <Group blendMode="multiply">
        <Circle cx={r} cy={r} r={r} color="cyan" />
        <Circle cx={size - r} cy={r} r={r} color="magenta" />
        <Circle cx={size / 2} cy={size - r} r={r} color="yellow" />
      </Group>,
	  );
	  expect(image).toBeDefined();
	  expect(await image.readPixels()).toBeTruthy();
  });
});
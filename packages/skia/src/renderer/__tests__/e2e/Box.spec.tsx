import React from "react";

import { checkImage, docPath, itRunsNodeOnly } from "../../../__tests__/setup";
import { Box, BoxShadow, Fill, FitBox } from "../../components";
import { surface, importSkia, PIXEL_RATIO } from "../setup";
import { AlphaType, ColorType } from "../../../skia/types";

describe("Box", () => {
  it("should draw a box with inner and outer shadow", async () => {
    const { rect, rrect } = importSkia();
    const { width } = surface;
    const size = width / 2;
    const d = 10 * PIXEL_RATIO;
    const img = await surface.draw(
      <>
        <Fill color="#add8e6" />
        <Box
          box={rrect(rect(size / 2, size / 2, size, size), 24, 24)}
          color="#add8e6"
        >
          <BoxShadow dx={d} dy={d} blur={d} color="#93b8c4" inner />
          <BoxShadow dx={-d} dy={-d} blur={d} color="#c7f8ff" inner />
          <BoxShadow dx={d} dy={d} blur={d} color="#93b8c4" />
          <BoxShadow dx={-d} dy={-d} blur={d} color="#c7f8ff" />
        </Box>
      </>
    );
    await checkImage(img, docPath("box/box-shadow.png"));
  });
  it("should render negative values", async () => {
    const { rect } = importSkia();
    const { width } = surface;
    const w = width;
    const h = width;
    const src = { x: 15, y: 15, width: w - 30, height: h - 30 };
    const img = await surface.draw(
      <FitBox src={src} dst={rect(30, 15, w - 30, h - 10)}>
        <Box box={src} color={"white"}>
          <BoxShadow dx={5} dy={12} blur={5} color={"red"} />
          <BoxShadow dx={5} dy={12} blur={5} color={"red"} />
          <BoxShadow dx={-5} dy={-12} blur={5} color={"green"} />
          <BoxShadow dx={-5} dy={-12} blur={5} color={"green"} />
        </Box>
      </FitBox>
    );
    await checkImage(img, "snapshots/box/box-shadow2.png");
  });
  it("should render have rounded corners", async () => {
    const { rect } = importSkia();
    const { width } = surface;
    const w = width;
    const h = width;
    const src = { x: 15, y: 15, width: w - 30, height: h - 30 };
    const border = { rect: src, rx: 10, ry: 10 };
    const img = await surface.draw(
      <FitBox src={src} dst={rect(30, 15, w - 30, h - 10)}>
        <Box box={border} color={"white"}>
          <BoxShadow dx={5} dy={12} blur={5} color={"red"} />
          <BoxShadow dx={5} dy={12} blur={5} color={"red"} />
          <BoxShadow dx={-5} dy={-12} blur={5} color={"green"} />
          <BoxShadow dx={-5} dy={-12} blur={5} color={"green"} />
        </Box>
      </FitBox>
    );
    await checkImage(img, "snapshots/box/box-shadow3.png");
  });

  it("should draw a box with red stroke", async () => {
    const { width } = surface;
    const size = width / 2;
    const img = await surface.draw(
      <>
        <Fill color="white" />
        <Box
          box={{ width: size, height: size, x: 1 / 3, y: 1 / 3 }}
          color="red"
          style="stroke"
          strokeWidth={2 / 3}
        />
      </>
    );
    await checkImage(img, "snapshots/box/box-stroke.png");
  });

  it("should draw a shadow with opacity", async () => {
    const { rect } = importSkia();
    const { width } = surface;
    const size = width / 2;
    const img = await surface.draw(
      <>
        <Fill color="white" />
        <Box box={rect(size / 2, size / 2, size, size)} color="red">
          <BoxShadow
            dx={0}
            dy={0}
            blur={5}
            spread={10}
            inner
            color={"rgba(0, 0, 255, 0.5)"}
          />
        </Box>
      </>
    );
    await checkImage(img, "snapshots/box/box-shadow-opacity.png");
  });

  itRunsNodeOnly("should anti-alias the edge of an inner shadow", async () => {
    const { rect } = importSkia();
    // The box covers half of the pixels of its first column, the 11th one.
    const image = await surface.draw(
      <>
        <Fill color="white" />
        <Box box={rect(10.5 / PIXEL_RATIO, 10, 50, 50)} color="white">
          <BoxShadow dx={0} dy={0} spread={20} blur={1} color="black" inner />
        </Box>
      </>
    );
    const readGray = async (x: number) =>
      (await image.readPixels(x, 60, {
        width: 1,
        height: 1,
        colorType: ColorType.RGBA_8888,
        alphaType: AlphaType.Unpremul,
      }))![0];
    expect(await readGray(9)).toBe(255);
    expect(Math.abs((await readGray(10)) - 128)).toBeLessThan(10);
    expect(await readGray(11)).toBe(0);
  });
});

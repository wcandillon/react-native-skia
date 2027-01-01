import fs from "fs";

import React from "react";

import {
  checkImage,
  docPath,
  itRunsE2eOnly,
  itRunsE2eAndWeb,
} from "../../../__tests__/setup";
import { importSkia, resolveFile, surface } from "../setup";
import { AlphaType, ColorType } from "../../../skia/types";
import type { SkFontMgr } from "../../../skia/types";
import {
  Blur,
  ColorMatrix,
  Fill,
  Group,
  ImageSVG,
  OpacityMatrix,
  Paint,
  fitbox,
} from "../../components";

import { SVGAsset } from "./setup";

const circle = new SVGAsset(
  `<svg viewBox='0 0 20 20' width="20" height="20" xmlns='http://www.w3.org/2000/svg'>
<circle cx='10' cy='10' r='10' fill='#00FFFF'/>
</svg>`,
  20,
  20
);

const circleWithText = new SVGAsset(
  `<svg viewBox='0 0 20 20' width="20" height="20" xmlns='http://www.w3.org/2000/svg'>
<circle cx='10' cy='10' r='10' fill='#00FFFF'/>
<text x="20" y="35" class="small">My</text>
</svg>`,
  20,
  20
);

const tiger = new SVGAsset(
  fs.readFileSync("src/skia/__tests__/assets/tiger.svg", "utf-8"),
  800,
  800
);

const RobotoRegular = Array.from(
  resolveFile("skia/__tests__/assets/Roboto-Regular.ttf")
);

const robotoText = `<svg viewBox='0 0 64 32' width="64" height="32" xmlns='http://www.w3.org/2000/svg'>
<text x="2" y="26" font-family="Roboto" font-size="24" fill="black">Hi</text>
</svg>`;

const svgWithoutSize = new SVGAsset(
  `<svg viewBox='0 0 20 20' xmlns='http://www.w3.org/2000/svg'>
<circle cx='10' cy='10' r='10' fill='#00FFFF'/>
</svg>`,
  -1,
  -1
);

describe("Displays SVGs", () => {
  itRunsE2eAndWeb(
    "should return the with and height of the SVG canvas",
    async () => {
      const [width, height] = await surface.eval((Skia) => {
        const svg = Skia.SVG
          .MakeFromString(`<svg viewBox='0 0 20 20' width="20" height="20" xmlns='http://www.w3.org/2000/svg'>
      <circle cx='10' cy='10' r='10' fill='#00ffff'/>
    </svg>`)!;
        return [svg.width(), svg.height()];
      });
      expect(width).toBe(20);
      expect(height).toBe(20);
    }
  );

  itRunsE2eAndWeb(
    "should throw a SkiaDecodeError for malformed SVG strings",
    async () => {
      const error = await surface.eval((Skia) => {
        try {
          Skia.SVG.MakeFromString("<not-svg>");
          return null;
        } catch (e) {
          const err = e as Error & { format?: string };
          return { name: err.name, format: err.format };
        }
      });
      expect(error).toEqual({ name: "SkiaDecodeError", format: "svg" });
    }
  );

  itRunsE2eAndWeb(
    "should throw a SkiaDecodeError for malformed SVG data",
    async () => {
      const error = await surface.eval((Skia) => {
        const data = Skia.Data.fromBytes(
          new Uint8Array([60, 110, 111, 116, 45, 115, 118, 103, 62])
        );
        try {
          Skia.SVG.MakeFromData(data);
          return null;
        } catch (e) {
          const err = e as Error & { format?: string };
          return { name: err.name, format: err.format };
        }
      });
      expect(error).toEqual({ name: "SkiaDecodeError", format: "svg" });
    }
  );

  itRunsE2eOnly("should render the SVG scaled properly", async () => {
    const { rect } = importSkia();
    const { width, height } = surface;
    const src = rect(0, 0, circle.width(), circle.height());
    const dst = rect(0, 0, width, height);
    const image = await surface.draw(
      <>
        <Fill color="white" />
        <Group transform={fitbox("contain", src, dst)}>
          <ImageSVG svg={circle} />
        </Group>
      </>
    );
    await checkImage(image, docPath("svg.png"));
  });

  itRunsE2eOnly("should set the SVG base layer", async () => {
    const { width, height } = surface;
    const image = await surface.draw(
      <>
        <Fill color="white" />
        <ImageSVG svg={svgWithoutSize} width={width} height={height} />
      </>
    );
    await checkImage(image, docPath("svg.png"));
  });

  itRunsE2eOnly("should set the SVG base layer", async () => {
    const { width, height } = surface;
    const image = await surface.draw(
      <>
        <Fill color="white" />
        <ImageSVG
          svg={svgWithoutSize}
          x={width / 2}
          y={height / 2}
          width={width / 2}
          height={height / 2}
        />
      </>
    );
    await checkImage(image, docPath("svg2.png"));
  });

  itRunsE2eOnly(
    "should set the SVG base layer using the rect prop",
    async () => {
      const { Skia } = importSkia();
      const { width, height } = surface;
      const image = await surface.draw(
        <>
          <Fill color="white" />
          <ImageSVG
            svg={svgWithoutSize}
            rect={Skia.XYWHRect(width / 2, height / 2, width / 2, height / 2)}
          />
        </>
      );
      await checkImage(image, docPath("svg2.png"));
    }
  );

  itRunsE2eAndWeb("should apply an image filter to the svg", async () => {
    const { rect } = importSkia();
    const { width, height } = surface;

    const src = rect(0, 0, tiger.width(), tiger.height());
    const dst = rect(0, 0, width, height);
    const image = await surface.draw(
      <>
        <Fill color="white" />
        <Group
          transform={fitbox("contain", src, dst)}
          layer={
            <Paint>
              <Blur blur={10} />
            </Paint>
          }
        >
          <ImageSVG svg={tiger} x={0} y={0} width={800} height={800} />
        </Group>
      </>
    );
    await checkImage(image, docPath("blurred-tiger.png"));
  });

  itRunsE2eOnly("should apply an opacity filter to the svg", async () => {
    const { rect } = importSkia();
    const { width, height } = surface;

    const src = rect(0, 0, tiger.width(), tiger.height());
    const dst = rect(0, 0, width, height);
    const image = await surface.draw(
      <>
        <Fill color="white" />
        <Group
          transform={fitbox("contain", src, dst)}
          layer={
            <Paint>
              <ColorMatrix matrix={OpacityMatrix(0.5)} />
            </Paint>
          }
        >
          <ImageSVG svg={tiger} x={0} y={0} width={800} height={800} />
        </Group>
      </>
    );
    // TODO: Currently there are artifacts on Graphite/iOS
    await checkImage(image, docPath("opacity-tiger.png"), {
      maxPixelDiff: 1000,
    });
  });

  itRunsE2eOnly("text shouldn't crash on iOS", async () => {
    const { rect } = importSkia();
    const { width, height } = surface;
    const src = rect(0, 0, circle.width(), circle.height());
    const dst = rect(0, 0, width, height);
    const image = await surface.draw(
      <>
        <Fill color="white" />
        <Group transform={fitbox("contain", src, dst)}>
          <ImageSVG svg={circleWithText} />
        </Group>
      </>
    );
    await checkImage(image, docPath("svg.png"));
  });

  itRunsE2eOnly(
    "should accept a TypefaceFontProvider as the font manager",
    async () => {
      const result = await surface.eval(
        (Skia, ctx) => {
          const roboto = Skia.Typeface.MakeFromData(
            Skia.Data.fromBytes(new Uint8Array(ctx.RobotoRegular))
          )!;
          const provider = Skia.TypefaceFontProvider.Make();
          provider.registerFont(roboto, "Roboto");
          const fromString = Skia.SVG.MakeFromString(ctx.svg, provider)!;
          const fromData = Skia.SVG.MakeFromData(
            Skia.Data.fromBytes(new Uint8Array(ctx.svgBytes)),
            provider
          )!;
          const fromSystem = Skia.SVG.MakeFromString(
            ctx.svg,
            Skia.FontMgr.System()
          );
          const offscreen = Skia.Surface.MakeOffscreen(64, 32)!;
          const canvas = offscreen.getCanvas();
          canvas.drawColor(Skia.Color("white"));
          canvas.drawSVG(fromString);
          return canvas
            .readPixels(0, 0, {
              width: 64,
              height: 32,
              colorType: ctx.colorType,
              alphaType: ctx.alphaType,
            })
            .then((pixels) => {
              let inked = 0;
              for (let i = 0; i < pixels!.length; i += 4) {
                if (pixels![i] < 128) {
                  inked++;
                }
              }
              return {
                fromString: [fromString.width(), fromString.height()],
                fromData: [fromData.width(), fromData.height()],
                fromSystem: fromSystem !== null,
                inked,
              };
            });
        },
        {
          RobotoRegular,
          svg: robotoText,
          svgBytes: Array.from(Buffer.from(robotoText)),
          colorType: ColorType.RGBA_8888,
          alphaType: AlphaType.Unpremul,
        }
      );
      expect(result.fromString).toEqual([64, 32]);
      expect(result.fromData).toEqual([64, 32]);
      expect(result.fromSystem).toBe(true);
      expect(result.inked).toBeGreaterThan(0);
    }
  );

  itRunsE2eOnly(
    "should reject a font manager of a different type",
    async () => {
      const message = await surface.eval(
        (Skia, ctx) => {
          try {
            Skia.SVG.MakeFromString(
              ctx.svg,
              Skia.Paint() as unknown as SkFontMgr
            );
            return "did not throw";
          } catch (e) {
            return (e as Error).message;
          }
        },
        { svg: robotoText }
      );
      expect(message).toContain("Expected FontMgr but got different type");
    }
  );
});

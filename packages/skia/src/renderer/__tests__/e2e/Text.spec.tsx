import React from "react";

import {
  checkImage,
  itRunsCIAndNodeOnly,
  itSkipsCanvasKit,
  itRunsE2eAndWeb,
} from "../../../__tests__/setup";
import { Fill, Group, Rect, Text, TextPath } from "../../components";
import { fonts, importSkia, resolveFile, surface } from "../setup";

const RobotoMedium = Array.from(
  resolveFile("skia/__tests__/assets/Roboto-Medium.ttf")
);

const Amiri = Array.from(
  resolveFile("skia/__tests__/assets/Amiri-Regular.ttf")
);

describe("Text", () => {
  // The NotoColorEmoji font is not supported on iOS
  itRunsCIAndNodeOnly("Glyph emojis", async () => {
    const font = fonts.NotoColorEmoji;
    const result = await surface.eval(
      (_Skia, ctx) => {
        return ctx.font.getGlyphIDs("😉😍");
      },
      { font }
    );
    expect(result).toEqual(surface.OS === "ios" ? [0, 0] : [892, 896]);
  });
  it("Should set embolden and embedded bitmaps on a font", async () => {
    const result = await surface.eval((Skia) => {
      const font = Skia.Font();
      const initial = font.isEmbolden();
      font.setEmbolden(true);
      const emboldened = font.isEmbolden();
      font.setEmbolden(false);
      font.setEmbeddedBitmaps(true);
      font.setEmbeddedBitmaps(false);
      return {
        initial,
        emboldened,
        restored: font.isEmbolden(),
        setEmbeddedBitmaps: typeof font.setEmbeddedBitmaps,
      };
    });
    expect(result).toEqual({
      initial: false,
      emboldened: true,
      restored: false,
      setEmbeddedBitmaps: "function",
    });
  });
  it("Should make a font without a typeface", async () => {
    const result = await surface.eval((Skia) =>
      Skia.Font(undefined, 20).getSize()
    );
    expect(result).toBe(20);
  });

  it("Should calculate chinese text width correctly", async () => {
    const font = fonts.NotoSansSCRegular;
    const result = await surface.eval(
      (_Skia, ctx) => {
        return ctx.font
          .getGlyphWidths(ctx.font.getGlyphIDs("欢迎"))
          .reduce((sum, glyphWidth) => sum + glyphWidth, 0);
      },
      { font }
    );
    expect(result).toBe(64);
  });
  it("Should calculate the text width as the sum of the glyph advances", async () => {
    const font = fonts.DinMedium;
    const result = await surface.eval(
      (_Skia, ctx) => {
        ctx.font.setLinearMetrics(true);
        const text = "Lorem ipsum dolor sit amet";
        const advances = ctx.font.getGlyphWidths(ctx.font.getGlyphIDs(text));
        // eslint-disable-next-line @typescript-eslint/no-deprecated -- the case checks getTextWidth itself
        const width = ctx.font.getTextWidth(text);
        ctx.font.setLinearMetrics(false);
        return {
          width,
          advances: advances.reduce((sum, advance) => sum + advance, 0),
          fractional: advances.some((advance) => advance % 1 !== 0),
        };
      },
      { font }
    );
    expect(result.fractional).toBe(true);
    expect(result.width).toBeCloseTo(result.advances, 4);
  });
  itRunsE2eAndWeb("Should calculate text width correctly", async () => {
    const font = fonts.DinMedium;
    const result = await surface.eval(
      (_Skia, ctx) => {
        return ctx.font.measureText(
          "Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do"
        ).width;
      },
      { font }
    );
    expect(result).toBeLessThan(1000);
  });

  itRunsE2eAndWeb("should draw the text bound measure correctly", async () => {
    const font = fonts.DinMedium;
    const bounds = await surface.eval(
      (_Skia, ctx) => {
        // Plain numbers: on the web, the ones of a rect are getters, which do
        // not travel back.
        const { x, y, width, height } = ctx.font.measureText("Lorem ipsum");
        return { x, y, width, height };
      },
      { font }
    );
    const image = await surface.draw(
      <>
        <Fill color="white" />
        <Group>
          <Rect
            color="orange"
            x={bounds.x + 0}
            y={bounds.y + 64}
            width={bounds.width}
            height={bounds.height}
          />
          <Text x={0} y={64} text="Lorem ipsum" font={font} />
        </Group>
      </>
    );
    await checkImage(image, `snapshots/text/text-bounds-${surface.OS}.png`);
  });

  it("Should draw text along a circle", async () => {
    const font = fonts.RobotoMedium;
    const { Skia } = importSkia();
    const r = surface.width / 2;
    const path = Skia.Path.Circle(r, r, r / 2);
    const image = await surface.draw(
      <>
        <Fill color="white" />
        <Group transform={[{ rotate: Math.PI }]} origin={Skia.Point(r, r)}>
          <TextPath font={font} path={path} text="Hello World!" />
        </Group>
      </>
    );
    await checkImage(image, `snapshots/text/text-path1-${surface.OS}.png`);
  });

  itSkipsCanvasKit("Should draw text along a path", async () => {
    const font = fonts.NotoSansSCRegular;
    const image = await surface.draw(
      <>
        <Fill color="white" />
        <Group>
          <TextPath
            font={font}
            path="M10,90 Q90,90 90,45 Q90,10 50,10 Q10,10 10,40 Q10,70 45,70 Q70,70 75,50"
            text="Quick brown fox jumps over the lazy dog."
          />
        </Group>
      </>
    );
    await checkImage(image, `snapshots/text/text-path2-${surface.OS}.png`);
  });

  itSkipsCanvasKit(
    "Should create a path from text with Roboto font",
    async () => {
      const img = await surface.drawOffscreen(
        (Skia, canvas, ctx) => {
          const roboto = Skia.Typeface.MakeFromData(
            Skia.Data.fromBytes(new Uint8Array(ctx.RobotoMedium))
          )!;
          const font = Skia.Font(roboto, 64);
          const path = Skia.Path.MakeFromText("Hello", 0, 64, font);
          if (path) {
            const paint = Skia.Paint();
            paint.setColor(Skia.Color("black"));
            canvas.drawColor(Skia.Color("white"));
            canvas.drawPath(path, paint);
          }
        },
        {
          RobotoMedium,
        }
      );
      await checkImage(img, `snapshots/text/path-from-text-${surface.OS}.png`);
    }
  );

  itSkipsCanvasKit(
    "Should create a path from Arabic text with Amiri font",
    async () => {
      const img = await surface.drawOffscreen(
        (Skia, canvas, ctx) => {
          const amiri = Skia.Typeface.MakeFromData(
            Skia.Data.fromBytes(new Uint8Array(ctx.Amiri))
          )!;
          const font = Skia.Font(amiri, 64);
          const path = Skia.Path.MakeFromText("مرحبا", 0, 64, font);
          if (path) {
            const paint = Skia.Paint();
            paint.setColor(Skia.Color("black"));
            canvas.drawColor(Skia.Color("white"));
            canvas.drawPath(path, paint);
          }
        },
        {
          Amiri,
        }
      );
      await checkImage(
        img,
        `snapshots/text/path-from-arabic-text-${surface.OS}.png`
      );
    }
  );
});

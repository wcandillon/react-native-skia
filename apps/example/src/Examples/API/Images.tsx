import React, { useMemo } from "react";
import { ScrollView, useWindowDimensions } from "react-native";
import { useImage, Canvas, Image, Rect } from "react-native-skia";

import { Title } from "./components/Title";

const fits = [
  "contain",
  "fill",
  "cover",
  "fitHeight",
  "fitWidth",
  "scaleDown",
  "none",
] as const;

// The bytes do not decode as an image: the loading hook passes the
// factory's SkiaDecodeError to onError.
const expectDecodeError = (err: Error) => {
  const { format } = err as Error & { format?: string };
  if (err.name !== "SkiaDecodeError" || format !== "image") {
    throw new Error(
      `Expected a SkiaDecodeError of format 'image' - got ${err.name}: '${err.message}'`
    );
  }
};

// The resource cannot be loaded: like fetch(), Data.fromURI rejects with a
// TypeError, which the loading hook passes to onError.
const expectLoadError = (err: Error) => {
  if (err.name !== "TypeError") {
    throw new Error(`Expected a TypeError - got ${err.name}: '${err.message}'`);
  }
};

export const Images = () => {
  // Verifies that the error handler for images are working correctly.
  useImage(new Uint8Array([0, 0, 0, 255]), expectDecodeError);
  useImage("https://reactjs.org/invalid.jpg", expectLoadError);

  // Verifies that we can use this hook with a null/undefined input parameter
  useImage(null);
  useImage(undefined);

  const oslo = useImage(require("../../assets/oslo.jpg"));
  const coffee = useImage("https://picsum.photos/id/1060/640/360");

  const { width: wWidth } = useWindowDimensions();
  const SIZE = wWidth / 3;
  const S2 = 60;
  const PAD = (SIZE - S2) / 2;

  const rects = useMemo(
    () => [
      { x: 0, y: PAD, width: SIZE, height: S2 },
      { x: SIZE + PAD, y: 0, width: S2, height: SIZE },
      { x: 2 * SIZE, y: 0, width: SIZE, height: SIZE },
    ],
    [PAD, SIZE]
  );

  return (
    <ScrollView>
      {fits.map((fit, i) => (
        <React.Fragment key={i}>
          <Title>{`fit="${fit}"`}</Title>
          <Canvas style={{ width: wWidth, height: SIZE }} key={fit}>
            {rects.map(({ x, y, width, height }, index) => {
              return (
                <React.Fragment key={index}>
                  <Rect
                    key={index}
                    x={x}
                    y={y}
                    width={width}
                    height={height}
                    color="lightblue"
                  />
                  <Image
                    image={oslo}
                    x={x}
                    y={y}
                    width={width}
                    height={height}
                    fit={fit}
                  />
                </React.Fragment>
              );
            })}
          </Canvas>
        </React.Fragment>
      ))}
      <Canvas
        style={{
          alignSelf: "center",
          width: 320,
          height: 180,
          marginVertical: PAD,
        }}
      >
        <Image
          image={coffee}
          x={0}
          y={0}
          width={320}
          height={180}
          fit="contain"
        />
      </Canvas>
    </ScrollView>
  );
};

# Backdrop Filters

[Read on the web](https://wcandillon.github.io/react-native-skia/docs/backdrops-filters/)

In Skia, backdrop filters are equivalent to their [CSS counterpart](https://developer.mozilla.org/en-US/docs/Web/CSS/backdrop-filter). They allow you to apply image filters such as blurring to the area behind a [clipping mask](https://wcandillon.github.io/react-native-skia/docs/group/index.md#clipping-operations). A backdrop filter extends the [Group component](https://wcandillon.github.io/react-native-skia/docs/group/index.md#clipping-operations). All properties from the [group component](https://wcandillon.github.io/react-native-skia/docs/group/index.md) can be applied to a backdrop filter.

The [clipping mask](https://wcandillon.github.io/react-native-skia/docs/group/index.md#clipping-operations) will be used to restrict the area of the backdrop filter.

## Backdrop Filter

Applies an image filter to the area behind the canvas or behind a defined clipping mask. The `filter` property is the image filter to use. All properties from the [group component](https://wcandillon.github.io/react-native-skia/docs/group/index.md) can be applied to a backdrop filter.

### Example

Apply a black and white color matrix to the clipping area:

```tsx
import {
  Canvas,
  BackdropFilter,
  Image,
  ColorMatrix,
  useImage,
} from "react-native-skia";

// https://kazzkiq.github.io/svg-color-filter/
const BLACK_AND_WHITE = [
  0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0,
];

export const Filter = () => {
  const image = useImage(require("./assets/oslo.jpg"));

  return (
    <Canvas style={{ width: 256, height: 256 }}>
      <Image image={image} x={0} y={0} width={256} height={256} fit="cover" />
      <BackdropFilter
        clip={{ x: 0, y: 128, width: 256, height: 128 }}
        filter={<ColorMatrix matrix={BLACK_AND_WHITE} />}
      />
    </Canvas>
  );
};
```

<img src="https://wcandillon.github.io/react-native-skia/img/black-and-white-backdrop-filter.png" width="256" height="256" />

## Backdrop Blur

Creates a backdrop blur. All properties from the [group component](https://wcandillon.github.io/react-native-skia/docs/group/index.md) can be applied to a backdrop filter.

| Name | Type     | Description |
| :--- | :------- | :---------- |
| blur | `number` | Blur radius |

## Example

```tsx
import {
  Canvas,
  Fill,
  Image,
  BackdropBlur,
  useImage,
} from "react-native-skia";

export const Filter = () => {
  const image = useImage(require("./assets/oslo.jpg"));

  return (
    <Canvas style={{ width: 256, height: 256 }}>
      <Image image={image} x={0} y={0} width={256} height={256} fit="cover" />
      <BackdropBlur blur={4} clip={{ x: 0, y: 128, width: 256, height: 128 }}>
        <Fill color="rgba(0, 0, 0, 0.2)" />
      </BackdropBlur>
    </Canvas>
  );
};
```

<img src="https://wcandillon.github.io/react-native-skia/img/blur-backdrop-filter.png" width="256" height="256" />

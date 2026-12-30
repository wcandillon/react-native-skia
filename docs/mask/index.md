# Mask

[Read on the web](https://wcandillon.github.io/react-native-skia/docs/mask/)

The `Mask` component hides an element by masking the content at specific points.
Just like its [CSS counterpart](https://developer.mozilla.org/en-US/docs/Web/CSS/mask), there are two modes available:
* `alpha`: This mode indicates that the mask layer image's transparency (alpha channel) values should be used as the mask values. This is how masks work in Figma.
* `luminance`: This mode indicates that the luminance values of the mask layer image should be used as the mask values. This is how masks work in SVG.

The `mask` property is the drawing used as a mask, and the children are the drawings to mask.

By default, the mask is clipped to the content: only the masked content is drawn. With `clip={false}`, the mask drawing itself stays visible wherever the content doesn't cover it.

| Name      | Type                      | Description                                                   |
|:----------|:--------------------------|:--------------------------------------------------------------|
| mode?     | `alpha` or `luminance`    | Is it a luminance or alpha mask (default is `alpha`)          |
| clip?     | `boolean`                 | clip the mask so it doesn't exceed the content (default is `true`) |
| mask      | `ReactNode[] | ReactNode` | Mask definition                                               | 
| children  | `ReactNode[] | ReactNode` | Content to mask                                               |

## Alpha Mask

Opaque pixels will be visible and transparent pixels invisible.

```tsx
import {Canvas, Mask, Group, Circle, Rect} from "react-native-skia";

const Demo = () => (
  <Canvas style={{ width: 256, height: 256 }}>
    <Mask
      mask={
        <Group>
          <Circle cx={128} cy={128} r={128} opacity={0.5} />
          <Circle cx={128} cy={128} r={64} />
        </Group>
      }
    >
      <Rect x={0} y={0} width={256} height={256} color="lightblue" />
    </Mask>
  </Canvas>
);
```

### Result

<img src="https://wcandillon.github.io/react-native-skia/img/mask/alpha-mask.png" width="256" height="256" />

## Luminance Mask

White pixels will be visible and black pixels invisible.

```tsx
import {Canvas, Mask, Group, Circle, Rect} from "react-native-skia";

const Demo = () => (
  <Canvas style={{ width: 256, height: 256 }}>
    <Mask
      mode="luminance"
      mask={
        <Group>
          <Circle cx={128} cy={128} r={128} color="white" />
          <Circle cx={128} cy={128} r={64} color="black" />
        </Group>
      }
    >
      <Rect x={0} y={0} width={256} height={256} color="lightblue" />
    </Mask>
  </Canvas>
);
```

### Result

<img src="https://wcandillon.github.io/react-native-skia/img/mask/luminance-mask.png" width="256" height="256" />

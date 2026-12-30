# Text Path

[Read on the web](https://wcandillon.github.io/react-native-skia/docs/text/path/)

Draws text along a path.

| Name        | Type               |  Description                                                 |
|:------------|:-------------------|:-------------------------------------------------------------|
| path        | `Path` or `string` | Path to draw. Can be a string using the [SVG Path notation](https://developer.mozilla.org/en-US/docs/Web/SVG/Tutorial/Paths#line_commands) or an object created with `Skia.PathBuilder` |
| text        | `string`           | Text to draw                                                 |
| font        | `SkFont`             | Font to use                                                  |

## Example

```tsx
import {Canvas, Group, TextPath, Skia, useFont, vec, Fill} from "react-native-skia";

const size = 128;
const path = Skia.Path.Circle(size, size, size/2);

export const HelloWorld = () => {
  const font = useFont(require("./my-font.ttf"), 24);
  return (
    <Canvas style={{ flex: 1 }}>
      <Fill color="white" />
      <Group transform={[{ rotate: Math.PI }]} origin={vec(size, size)}>
        <TextPath font={font} path={path} text="Hello World!" />
      </Group>
    </Canvas>
  );
};
```

<img src="https://wcandillon.github.io/react-native-skia/img/text/text-path.png" width="256" height="256" />

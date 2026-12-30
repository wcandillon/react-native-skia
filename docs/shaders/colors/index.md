# Blending and Colors

[Read on the web](https://wcandillon.github.io/react-native-skia/docs/shaders/colors/)

## Blend Shader

Returns a shader that combines the given shaders with a BlendMode.

| Name        | Type           |  Description                    |
|:------------|:---------------|:--------------------------------|
| mode        | `BlendMode` | see [blend modes](https://wcandillon.github.io/react-native-skia/docs/paint/properties/index.md#blendmode). |
| children    | `ReactNode` | Shaders to blend |

### Example
```tsx
import React from "react";
import {
  Canvas,
  Rect,
  Turbulence,
  Skia,
  Shader,
  Fill,
  RadialGradient,
  Blend,
  vec
} from "react-native-skia";

export const BlendDemo = () => {
  return (
    <Canvas style={{ flex: 1 }}>
      <Rect x={0} y={0} width={256} height={256}>
        <Blend mode="difference">
          <RadialGradient
            r={128}
            c={vec(128, 128)}
            colors={["blue", "yellow"]}
          />
          <Turbulence freqX={0.05} freqY={0.05} octaves={4} />
        </Blend>
      </Rect>
    </Canvas>
  );
};
```
### Result
![Blend](</react-native-skia/_next/static/media/blend.3fvuczv5hi9vk.png>)

## Color Shader

Returns a shader with a given color.

| Name        | Type           |  Description                    |
|:------------|:---------------|:--------------------------------|
| color       | `string`       | Color                           |

### Example
```tsx
import React from "react";
import {
  Canvas,
  Skia,
  Fill,
  ColorShader
} from "react-native-skia";

export const BlendDemo = () => {
  return (
    <Canvas style={{ flex: 1 }}>
      <Fill>
        <ColorShader color="lightBlue" />
      </Fill>
    </Canvas>
  );
};
```
### Result
<img src="https://wcandillon.github.io/react-native-skia/img/shaders/color.png" width="256" height="256" />

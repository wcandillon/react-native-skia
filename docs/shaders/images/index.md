# Image Shaders

[Read on the web](https://wcandillon.github.io/react-native-skia/docs/shaders/images/)

## Image

Returns an image as a shader with the specified tiling.
It uses linear sampling unless `sampling` says otherwise.

| Name       | Type           |  Description                       |
|:-----------|:---------------|:-----------------------------------|
| image      | `SkImage`      | Image instance. |
| tx?        | `TileMode`     | Can be `clamp`, `repeat`, `mirror`, or `decal`. |
| ty?        | `TileMode`     | Can be `clamp`, `repeat`, `mirror`, or `decal`. |
| fit?       | `Fit`          | Calculate the transformation matrix to fit the rectangle defined by `rect`. See [images](https://wcandillon.github.io/react-native-skia/docs/images/index.md). |
| rect?      | `SkRect`       | The destination rectangle to calculate the transformation matrix via the `fit` property. |
| transform? | `Transforms3D` | see [transformations](https://wcandillon.github.io/react-native-skia/docs/group/index.md#transformations). |
| sampling? | `Sampling` | The method used to sample the image. see ([sampling options](https://wcandillon.github.io/react-native-skia/docs/images/index.md#sampling-options)). |

### Example
```tsx
import {
  Canvas,
  Circle,
  ImageShader,
  Skia,
  Shader,
  useImage
} from "react-native-skia";

const ImageShaderDemo = () => {
  const image = useImage(require("../../assets/oslo.jpg"));
  if (image === null) {
    return null;
  }
  return (
    <Canvas style={{ flex: 1 }}>
      <Circle cx={128} cy={128} r={128}>
        <ImageShader
          image={image}
          fit="cover"
          rect={{ x: 0, y: 0, width: 256, height: 256 }}
        />
      </Circle>
    </Canvas>
  );
};
```
### Result
![Image Shader](</react-native-skia/_next/static/media/image.2r3wthyjrapj0.png>)

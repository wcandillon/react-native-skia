# Mask Filters

[Read on the web](https://wcandillon.github.io/react-native-skia/docs/mask-filters/)

Mask filters are effects that manipulate the geometry and alpha channel of graphical objects. 

## BlurMask

Creates a blur mask filter.

| Name        | Type        |  Description                                          |
|:------------|:------------|:------------------------------------------------------|
| blur        | `number`    | Standard deviation of the Gaussian blur. Must be > 0. |
| style?      | `BlurStyle` | Can be `normal`, `solid`, `outer`, or `inner` (default is `normal`).        |
| respectCTM? | `boolean`   | if true the blur's sigma is modified by the CTM (default is `true`).      |

### Example

```tsx
import {Canvas, Fill, Circle, BlurMask, vec} from "react-native-skia";

const MaskFilterDemo = () => {
  return (
    <Canvas style={{ flex: 1}}>
      <Circle c={vec(128)} r={128} color="lightblue">
        <BlurMask blur={20} style="normal" />
      </Circle>
    </Canvas>
  );
};
```

| Style  |  Result                           |       |                                  |
|:-------|:----------------------------------|:----- |:---------------------------------|
| normal | ![Normal](</react-native-skia/_next/static/media/blur-normal.2s01zju9ogzwk.png>) | inner | ![Inner](</react-native-skia/_next/static/media/blur-inner.1hzu0__-zes8u.png>)  |
| solid  | ![Solid](</react-native-skia/_next/static/media/blur-solid.2g-z61mxt8z3a.png>)   | outer | ![Outer](</react-native-skia/_next/static/media/blur-outer.1ogzl7kt16cdp.png>)  |

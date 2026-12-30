# Ellipses

[Read on the web](https://wcandillon.github.io/react-native-skia/docs/shapes/ellipses/)

## Circle

Draws a circle.

| Name | Type     |  Description     |
|:-----|:---------|:-----------------|
| cx   | `number` | Start point.     |
| cy   | `number` | End point.       |
| r    | `number` | Radius.          |

```tsx
import {Canvas, Circle} from "react-native-skia";

const CircleDemo = () => {
  const r = 128;
  return (
    <Canvas style={{ flex: 1 }}>
      <Circle cx={r} cy={r} r={r} color="lightblue" />
    </Canvas>
  );
};
```

![Circle](</react-native-skia/_next/static/media/circle.2pjdjuioxn5lj.png>)

## Oval

Draws an oval based on its bounding rectangle.

| Name   | Type     |  Description                                |
|:-------|:---------|:--------------------------------------------|
| x      | `number` | X coordinate of the bounding rectangle.     |
| y      | `number` | Y coordinate of the bounding rectangle.     |
| width  | `number` | Width of the bounding rectangle.            |
| height | `number` | Height of the bounding rectangle.           |

```tsx
import {Canvas, Oval} from "react-native-skia";

const OvalDemo = () => {
  return (
    <Canvas style={{ flex: 1 }}>
      <Oval x={64} y={0} width={128} height={256} color="lightblue" />
    </Canvas>
  );
};
```

![Oval](</react-native-skia/_next/static/media/oval.0s9sr578g1kyd.png>)

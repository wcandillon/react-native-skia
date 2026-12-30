# Painting

[Read on the web](https://wcandillon.github.io/react-native-skia/docs/paint/overview/)

Anytime you draw something in Skia, you want to specify what color it is, how it blends with the background, or what style to draw it in.
We call these painting attributes.
And in React Native Skia, these attributes can be specified as properties or as children of a drawing component (`<Rect />`, or `<Circle />` for instance) or a `<Group />`.
There is also a `<Paint />` component which can be assigned directly to a drawing or group via its reference.

The following painting attributes can be assigned as properties:
* [color](https://wcandillon.github.io/react-native-skia/docs/paint/properties/index.md#color)            
* [blendMode](https://wcandillon.github.io/react-native-skia/docs/paint/properties/index.md#blendmode)     
* [style](https://wcandillon.github.io/react-native-skia/docs/paint/properties/index.md#style)             
* [strokeWidth](https://wcandillon.github.io/react-native-skia/docs/paint/properties/index.md#strokewidth) 
* [strokeJoin](https://wcandillon.github.io/react-native-skia/docs/paint/properties/index.md#strokejoin)   
* [strokeCap](https://wcandillon.github.io/react-native-skia/docs/paint/properties/index.md#strokecap)     
* [strokeMiter](https://wcandillon.github.io/react-native-skia/docs/paint/properties/index.md#strokemiter) 
* [opacity](https://wcandillon.github.io/react-native-skia/docs/paint/properties/index.md#opacity)
* [antiAlias](https://wcandillon.github.io/react-native-skia/docs/paint/properties/index.md#antialias)            

The following painting attributes can be assigned as children:
* [Shaders](https://wcandillon.github.io/react-native-skia/docs/shaders/overview/index.md) 
* [Image Filters](https://wcandillon.github.io/react-native-skia/docs/image-filters/overview/index.md)
* [Color Filters](https://wcandillon.github.io/react-native-skia/docs/color-filters/index.md)
* [Mask Filters](https://wcandillon.github.io/react-native-skia/docs/mask-filters/index.md)
* [Path Effects](https://wcandillon.github.io/react-native-skia/docs/path-effects/index.md)

## Fills and Strokes

In Skia, a paint has a style property to indicate whether it is a fill or a stroke paint.
When drawing something, you can pass Paint components as children to add strokes and fills.
In the example below, the circle has one light blue fill and two stroke paints.

```tsx
import {Canvas, Circle, Paint, vec} from "react-native-skia";

const width = 256;
const height = 256;

export const PaintDemo = () => {
  const strokeWidth = 10;
  const c = vec(width / 2, height / 2);
  const r = (width - strokeWidth) / 2;
  return (
    <Canvas style={{ width, height}}>
       <Circle c={c} r={r} color="red">
        <Paint color="lightblue" />
        <Paint color="#adbce6" style="stroke" strokeWidth={strokeWidth} />
        <Paint color="#ade6d8" style="stroke" strokeWidth={strokeWidth / 2} />
      </Circle>
    </Canvas>
  );
};
```

<img alt="Paint Fill and strokes" src="https://wcandillon.github.io/react-native-skia/img/paint/stroke.png" width="256" height="256" />

## Inheritance

Descendants inherit the paint attributes.
In the example below, the first circle will be filled with a light blue color, and the second circle will have a light blue stroke.  

```tsx
import {Canvas, Circle, Paint, Group} from "react-native-skia";

const width = 256;
const height = 256;

export const PaintDemo = () => {
  const r = width / 6;
  return (
    <Canvas style={{ width, height }}>
      <Group color="lightblue">
        <Circle cx={r} cy={r} r={r} />
        <Group style="stroke" strokeWidth={10}>
          <Circle cx={3 * r} cy={3 * r} r={r} />
        </Group>
      </Group>
    </Canvas>
  );
};
```

<img alt="Paint Inheritance" src="https://wcandillon.github.io/react-native-skia/img/paint/inheritance.png" width="256" height="256" />

Complex painting attributes like a shader or an image filter can be passed as children to a group or a drawing.

```tsx
import {Canvas, Circle, Group, LinearGradient, vec} from "react-native-skia";

const width = 256;
const height = 256;

export const PaintDemo = () => {
  const r = width/2;
  return (
    <Canvas style={{ width, height }}>
      <Circle cx={r} cy={r} r={r}>
        <LinearGradient
          start={vec(0, 0)}
          end={vec(2 * r, 2 * r)}
          colors={["#00ff87", "#60efff"]}
        />
      </Circle>
      <Group>
        <LinearGradient
          start={vec(2 * r, 2 * r)}
          end={vec(4 * r, 4 * r)}
          colors={["#0061ff", "#60efff"]}
        />
        <Circle cx={3 * r} cy={3 * r} r={r} />
      </Group>
    </Canvas>
  );
};
```

<img src="https://wcandillon.github.io/react-native-skia/img/paint/complex-paint.png" width="256" height="256" />

## Manual Paint Assignment

Finally, we can assign a ref to a Paint component for later use.

```tsx
import {Canvas, Circle, Paint, Skia} from "react-native-skia";
const width = 256;
const height = 256;
const r = width / 2;
const paint = Skia.Paint();
paint.setColor(Skia.Color("lightblue"));

export const PaintDemo = () => {
  return (
    <Canvas style={{ flex: 1 }}>
      <Circle paint={paint} cx={r} cy={r} r={r} />
    </Canvas>
  );
};
```

<img src="https://wcandillon.github.io/react-native-skia/img/paint/assignement.png" width="256" height="256" />

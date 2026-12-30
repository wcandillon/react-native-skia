# Hello World

[Read on the web](https://wcandillon.github.io/react-native-skia/docs/getting-started/hello-world/)

React Native Skia provides a declarative API using its own React Renderer.

```tsx
import React from "react";
import { Canvas, Circle, Group } from "react-native-skia";

const App = () => {
  const width = 256;
  const height = 256;
  const r = width * 0.33;
  return (
    <Canvas style={{ width, height }}>
      <Group blendMode="multiply">
        <Circle cx={r} cy={r} r={r} color="cyan" />
        <Circle cx={width - r} cy={r} r={r} color="magenta" />
        <Circle cx={width / 2} cy={width - r} r={r} color="yellow" />
      </Group>
    </Canvas>
  );
};

export default App;
```

### Result

<img src="https://wcandillon.github.io/react-native-skia/img/getting-started/hello-world/blend-modes.png" width="256" height="256" alt="Hello World" />

import {
	Circle,
	drawOffscreen,
	getSkiaExports,
	Group,
	makeOffscreenSurface,
} from "react-native-skia/src/headless";
import { loadSkia } from "./loadSkia";
import React from "react";

// https://wcandillon.github.io/react-native-skia/docs/getting-started/headless/
(async () => {
	const width = 256;
	const height = 256;
	const size = 60;
	const r = size * 0.33;
	await loadSkia();
	// Once that Skia is loaded, you can access it via getSkiaExports()
	// Alternatively you can do const {Skia} = require("react-native-skia")
	const { Skia: _ } = getSkiaExports();
	const surface = makeOffscreenSurface(width, height);
	const image = await drawOffscreen(
		surface,
		<Group blendMode="multiply">
			<Circle cx={r} cy={r} r={r} color="cyan" />
			<Circle cx={size - r} cy={r} r={r} color="magenta" />
			<Circle cx={size / 2} cy={size - r} r={r} color="yellow" />
		</Group>,
	);
	// RGBA, unpremultiplied, row by row.
	console.log((await image.readPixels())?.length);
	// Cleaning up Skia resources
	image.dispose();
	surface.dispose();
})();

import { writeFileSync } from "node:fs";

import React from "react";
import {
	Circle,
	drawOffscreen,
	Group,
	LoadSkiaHeadless,
	LoadSkiaViaCanvasKitHeadless,
	makeOffscreenSurface,
} from "react-native-skia/src/headless";

// https://wcandillon.github.io/react-native-skia/docs/getting-started/headless/
(async () => {
	const size = 256;
	const r = size * 0.33;
	const canvasKit = process.argv.includes("--canvaskit");
	if (canvasKit) {
		// On the CPU.
		await LoadSkiaViaCanvasKitHeadless();
	} else {
		// Skia Graphite, on the GPU: the packages skia-wasm and webgpu.
		await LoadSkiaHeadless();
	}
	const surface = makeOffscreenSurface(size, size);
	const image = await drawOffscreen(
		surface,
		<Group blendMode="multiply">
			<Circle cx={r} cy={r} r={r} color="cyan" />
			<Circle cx={size - r} cy={r} r={r} color="magenta" />
			<Circle cx={size / 2} cy={size - r} r={r} color="yellow" />
		</Group>,
	);
	const output = process.argv.slice(2).find((arg) => !arg.startsWith("--")) ??
		"hello-world.png";
	writeFileSync(output, await image.encodeToBytes());
	console.log(`Wrote ${output} with ${canvasKit ? "CanvasKit" : "Graphite"}`);
	image.dispose();
	surface.dispose();
})();

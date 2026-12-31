# Monitoring the examples

Release builds of the example app report to a [Rétine](https://retine.dev)
project: the GPU and driver of the device, the errors of Skia's GPU device,
uncaught JavaScript errors, the time to the first frame of each canvas, the time
between its frames, and what `canvasRef.current.getStats()` counted. Each canvas
is reported under the name of its screen.

Debug builds, CI, the benchmarks and the web version report nothing. To turn it
off in a release build, bundle with `CI=true` (which opens the app on its tests)
or make `enabled` false in `src/monitoring/retine.ts`.

The project is the one of `retine.json`. Its key is public: it can only add
reports, not read them. To replace it, run `retine projects rotate-key` and
commit the new one; the builds made with the old key then stop reporting.

```sh
export RETINE_APP_VERSION=$(git describe --tags)   # to compare releases
export RETINE_TOUR_PORT=4260                       # only for the tour below
npx react-native bundle --entry-file index.js --platform android --dev false \
  --reset-cache --bundle-output dist/main.android.jsbundle --assets-dest dist/res
(cd android && ./gradlew assembleRelease)
```

`--reset-cache` matters: Babel inlines these variables, and Metro's cache does
not know it. `metro.config.js` gives the examples the `Canvas` of
`src/monitoring`, which wraps the one of React Native Skia.

## Tour

`tour.mjs` opens the examples one by one on a device, each in a launch of its
own. When the app dies, the next launch reports the signal and the top of the
native stack from logcat (Android only).

```sh
node monitoring/tour.mjs --device <adb serial> --label pixel8
node monitoring/tour.mjs --platform ios --app <bundle id> --device <simulator UDID>
node monitoring/tour.mjs --platform iphone --app <bundle id> --device <iPhone UDID> \
  --host <address of the Mac>
```

An iPhone cannot reach the Mac as localhost: bundle with `RETINE_TOUR_HOST` set
to the address given as `--host`, and set its Auto-Lock to Never. Nothing swipes
on it, and there are no screenshots.

Turn the animations of the phone on first: Reanimated skips them when the system
has them off, and the examples it drives stay still.

`--screens Breathe,API/Shapes` picks screens, `--seconds` how long each one
stays open. To run two Android devices at once, give each its own `--port`.
`--screenshots` saves a screenshot of each screen instead of touching it. Leave
`--relay` out for that pass: a canvas can report good frame times and still
draw the wrong thing. `--note` is put before the crashes reported, for a build
made to reproduce a bug.

For a phone without network, bundle with
`RETINE_ENDPOINT=http://localhost:4260/ingest` and pass the real endpoint as
`--relay`: the reports then travel over USB and the script forwards them.
The summaries land in `monitoring/results/` (git-ignored).

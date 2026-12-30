# Monitoring the examples

The example app can report to a [Rétine](https://retine.dev) project: the GPU
and driver of the device, the errors of Skia's GPU device, the time to the
first frame of each canvas, the time between its frames, and what
`canvasRef.current.getStats()` counted. Each canvas is reported under the name
of its screen.

It is off unless the bundle is made with the configuration of a project
(Settings → SDK in its dashboard), so a regular build reports nothing:

```sh
export RETINE_PROJECT_ID=... RETINE_KEY=... RETINE_ENDPOINT=...
export RETINE_APP_VERSION=$(git describe --tags)   # to compare releases
export RETINE_TOUR_PORT=4260                       # only for the tour below
npx react-native bundle --entry-file index.js --platform android --dev false \
  --reset-cache --bundle-output dist/main.android.jsbundle --assets-dest dist/res
(cd android && ./gradlew assembleRelease)
```

`--reset-cache` matters: Babel inlines these variables, and Metro's cache does
not know it. Use a release build, a debug one keeps what it measures on the
device. In such a bundle `metro.config.js` gives the examples the `Canvas` of
`src/monitoring`, which wraps the one of React Native Skia.

## Tour

`tour.mjs` opens the examples one by one on a device, each in a launch of its
own. When the app dies, the next launch reports the signal and the top of the
native stack from logcat (Android only).

```sh
node monitoring/tour.mjs --device <adb serial> --label pixel8
node monitoring/tour.mjs --platform ios --app <bundle id> --device <simulator UDID>
```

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

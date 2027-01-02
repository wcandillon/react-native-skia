import type { LinkingOptions } from "@react-navigation/native";
import { NavigationContainer, useNavigation } from "@react-navigation/native";
import React from "react";
import { Platform, StatusBar } from "react-native";
import type { HeaderBackButtonProps } from "@react-navigation/elements";
import { HeaderBackButton } from "@react-navigation/elements";
import { FiberProvider } from "its-fine";
import { GestureHandlerRootView } from "react-native-gesture-handler";
import { enableScreens } from "react-native-screens";

import { createStackNavigator } from "./components/Navigation";
import {
  ReanimatedExample,
  API,
  Aurora,
  Breathe,
  Filters,
  Gooey,
  GraphsScreen,
  Hue,
  Matrix,
  Glassmorphism,
  Neumorphism,
  PerformanceDrawingTest,
  TextBlobsBenchmark,
  Wallpaper,
  Vertices,
  Wallet,
  Severance,
  Transitions,
  Stickers,
  FrostedCard,
  SpeedTest,
  LiquidGlass,
  Pictures,
  WebGPU,
  HighBitDepth,
  Graphite,
  GraphiteCanvasExample,
  BackgroundGpu,
  AndroidViews,
  StarMap,
} from "./Examples";
import { CI, Tests } from "./Tests";
import { HomeScreen } from "./Home";
import type { StackParamList } from "./types";
import { useAssets } from "./Tests/useAssets";
import { Chess } from "./Examples/Chess";
import { apiScreenPaths } from "./Examples/API/linking";
import { Benchmark } from "./Examples/Benchmark";
import { BAKED_PLAN } from "./Examples/Benchmark/plan";
import { navigationRef } from "./monitoring/navigation";
import { startMonitoring } from "./monitoring/retine";
import { useTour } from "./monitoring/useTour";
import "./resolveAssetSourcePolyfill";
// The two lines below are needed by three.js
import "fast-text-encoding";
window.parent = window;

startMonitoring();

// A benchmark build (benchmarks/run.mjs) opens straight on its screen.
const initialRoute = (() => {
  if (BAKED_PLAN.autostart) {
    return "Benchmark";
  }
  return CI ? "Tests" : "Home";
})();

const linking: LinkingOptions<StackParamList> = {
  config: {
    screens: {
      Home: "",
      Vertices: "vertices",
      API: {
        path: "api",
        screens: apiScreenPaths,
      },
      LiquidGlass: "liquid-glass",
      Breathe: "breathe",
      Filters: "filters",
      Gooey: "gooey",
      Hue: "hue",
      Matrix: "matrix",
      Severance: "severance",
      Aurora: "aurora",
      Chess: "chess",
      Glassmorphism: "glassmorphism",
      Neumorphism: "neumorphism",
      Wallpaper: "wallpaper",
      Wallet: "wallet",
      Graphs: "graphs",
      Animation: "animation",
      Reanimated: "reanimated",
      Performance: "performance",
      TextBlobs: "text-blobs",
      Benchmark: "benchmark",
      Tests: "test",
      Transitions: "transitions",
      Stickers: "stickers",
      FrostedCard: "frosted-card",
      SpeedTest: "speedtest",
      Pictures: "pictures",
      WebGPU: "webgpu",
      HighBitDepth: "high-bit-depth",
      Graphite: "graphite",
      GraphiteCanvas: "graphite-canvas",
      AndroidViews: "android-views",
      BackgroundGpu: "background-gpu",
      StarMap: "star-map",
    },
  },
  // react-native-test-app registers its bundle id as the iOS URL scheme:
  // accept it next to rnskia://. Prefixes match case-sensitively, so both
  // spellings are listed.
  prefixes: [
    "rnskia://",
    "com.microsoft.ReactTestApp://",
    "com.microsoft.reacttestapp://",
    // Device builds signed with another bundle id register that id instead.
    "com.microsoft.ReactTestAppSkia42://",
    "com.microsoft.reacttestappskia42://",
  ],
};

const HeaderLeft = (props: HeaderBackButtonProps) => {
  const navigation = useNavigation();
  return (
    <HeaderBackButton
      {...props}
      onPress={() => {
        if (navigation.canGoBack()) {
          navigation.goBack();
        }
      }}
      testID="back"
    />
  );
};

// The desktop stack renders React Native views without native Screens support.
enableScreens(Platform.OS !== "macos");

const Tour = () => {
  useTour();
  return null;
};

const App = () => {
  const Stack = createStackNavigator<StackParamList>();
  const assets = useAssets();
  if (assets === null) {
    return null;
  }
  return (
    <FiberProvider>
      <Tour />
      <GestureHandlerRootView style={{ flex: 1 }}>
        <StatusBar hidden />
        <NavigationContainer ref={navigationRef} linking={linking}>
          <Stack.Navigator
            screenOptions={{
              headerLeft: HeaderLeft,
            }}
            initialRouteName={initialRoute}
          >
            <Stack.Screen
              name="Home"
              key="Home"
              component={HomeScreen}
              options={{
                title: "🎨 Skia",
              }}
            />
            <Stack.Screen
              key="Tests"
              name="Tests"
              options={{
                title: "🔧 Tests",
              }}
            >
              {(props) => <Tests {...props} assets={assets} />}
            </Stack.Screen>
            <Stack.Screen
              name="Vertices"
              component={Vertices}
              options={{
                header: () => null,
              }}
            />
            <Stack.Screen name="API" component={API} />
            <Stack.Screen name="LiquidGlass" component={LiquidGlass} />
            <Stack.Screen name="Breathe" component={Breathe} />
            <Stack.Screen
              name="Chess"
              component={Chess}
              options={{
                title: "👸🏼's Gambit",
              }}
            />
            <Stack.Screen name="Filters" component={Filters} />
            <Stack.Screen name="Gooey" component={Gooey} />
            <Stack.Screen name="Hue" component={Hue} />
            <Stack.Screen
              name="Matrix"
              component={Matrix}
              options={{
                header: () => null,
              }}
            />
            <Stack.Screen
              name="Severance"
              component={Severance}
              options={{
                header: () => null,
              }}
            />
            <Stack.Screen
              name="Aurora"
              component={Aurora}
              options={{
                header: () => null,
              }}
            />
            <Stack.Screen
              name="SpeedTest"
              component={SpeedTest}
              options={{
                header: () => null,
              }}
            />
            <Stack.Screen
              name="Glassmorphism"
              component={Glassmorphism}
              options={{
                header: () => null,
              }}
            />
            <Stack.Screen
              name="FrostedCard"
              component={FrostedCard}
              options={{
                header: () => null,
              }}
            />
            <Stack.Screen name="Neumorphism" component={Neumorphism} />
            <Stack.Screen
              name="Wallpaper"
              component={Wallpaper}
              options={{
                header: () => null,
              }}
            />
            <Stack.Screen
              name="Wallet"
              component={Wallet}
              options={{
                header: () => null,
              }}
            />
            <Stack.Screen name="Graphs" component={GraphsScreen} />
            <Stack.Screen name="Reanimated" component={ReanimatedExample} />
            <Stack.Screen name="Stickers" component={Stickers} />
            <Stack.Screen
              name="Transitions"
              component={Transitions}
              options={{
                header: () => null,
              }}
            />
            <Stack.Screen
              name="Performance"
              component={PerformanceDrawingTest}
            />
            <Stack.Screen
              name="TextBlobs"
              component={TextBlobsBenchmark}
              options={{ title: "🔤 Text Blobs" }}
            />
            <Stack.Screen
              name="Benchmark"
              component={Benchmark}
              options={{ headerShown: !BAKED_PLAN.autostart }}
            />
            <Stack.Screen name="Pictures" component={Pictures} />
            <Stack.Screen
              name="WebGPU"
              component={WebGPU}
              options={{
                header: () => null,
              }}
            />
            <Stack.Screen name="HighBitDepth" component={HighBitDepth} />
            <Stack.Screen name="Graphite" component={Graphite} />
            <Stack.Screen
              name="GraphiteCanvas"
              component={GraphiteCanvasExample}
            />
            <Stack.Screen name="AndroidViews" component={AndroidViews} />
            <Stack.Screen
              name="BackgroundGpu"
              component={BackgroundGpu}
              options={{ title: "🌙 Background GPU" }}
            />
            <Stack.Screen
              name="StarMap"
              component={StarMap}
              options={{
                header: () => null,
              }}
            />
          </Stack.Navigator>
        </NavigationContainer>
      </GestureHandlerRootView>
    </FiberProvider>
  );
};

// eslint-disable-next-line import/no-default-export
export default App;

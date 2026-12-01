import {
  dawnBackendsInSymbols,
  dawnPlatformBackend,
  dawnTargets,
} from "../dawn-configuration";

describe("dawn-configuration", () => {
  it("builds neither the Null nor the OpenGL backends, for every target", () => {
    for (const [name, target] of Object.entries(dawnTargets)) {
      expect({
        name,
        null: target.args.DAWN_ENABLE_NULL,
        openGLES: target.args.DAWN_ENABLE_OPENGLES,
        desktopGL: target.args.DAWN_ENABLE_DESKTOP_GL,
      }).toEqual({ name, null: "OFF", openGLES: "OFF", desktopGL: "OFF" });
    }
  });

  it("enables only the platform backend of each target", () => {
    for (const [name, target] of Object.entries(dawnTargets)) {
      const enabled = {
        vulkan: target.args.DAWN_ENABLE_VULKAN,
        metal: target.args.DAWN_ENABLE_METAL,
      };
      const expected = {
        vulkan: dawnPlatformBackend[target.os] === "vulkan" ? "ON" : "OFF",
        metal: dawnPlatformBackend[target.os] === "metal" ? "ON" : "OFF",
      };
      expect({ name, ...enabled }).toEqual({ name, ...expected });
    }
  });

  // Symbol names from the libraries of binaries 158.0.0, which still had the
  // Null backend: llvm-nm on Android (no leading underscore) and nm on Apple.
  describe("dawnBackendsInSymbols", () => {
    const androidSymbols = [
      "_ZN4dawn6native4null12ShaderModuleD0Ev",
      "_ZN4absl13InlinedVectorIN4dawn6native6vulkan6detail8VkHandleINS3_17VkTagVkBufferViewEP14VkBufferView_TEELm32ENSt6__ndk19allocatorIS9_EEE6resizeEm",
      "wgpuCreateInstance",
    ];
    const appleSymbols = [
      "__ZN4dawn6native5metal12GetMTLDeviceEP14WGPUDeviceImpl",
      "__ZN4dawn6native4null12ShaderModuleD0Ev",
      "_wgpuCreateInstance",
    ];

    it("finds the backends of a library with the Null backend", () => {
      expect(dawnBackendsInSymbols(androidSymbols.join("\n"))).toEqual([
        "null",
        "vulkan",
      ]);
      expect(dawnBackendsInSymbols(appleSymbols.join("\n"))).toEqual([
        "metal",
        "null",
      ]);
    });

    it("finds only the platform backend once Null is gone", () => {
      const withoutNull = (symbols: string[]) =>
        symbols.filter((symbol) => !symbol.includes("4null")).join("\n");
      expect(dawnBackendsInSymbols(withoutNull(androidSymbols))).toEqual([
        "vulkan",
      ]);
      expect(dawnBackendsInSymbols(withoutNull(appleSymbols))).toEqual([
        "metal",
      ]);
    });

    it("tells D3D namespaces apart", () => {
      expect(dawnBackendsInSymbols("_ZN4dawn6native5d3d116DeviceD0Ev")).toEqual(
        ["d3d11"]
      );
    });
  });
});

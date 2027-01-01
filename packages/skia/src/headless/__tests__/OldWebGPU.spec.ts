import { LoadSkiaHeadless } from "..";

jest.mock("webgpu/package.json", () => ({ version: "0.6.0" }));
jest.mock("webgpu", () => {
  throw new Error("An old version must not be loaded");
});

describe("Headless with an old webgpu", () => {
  it("says to update it", async () => {
    await expect(LoadSkiaHeadless()).rejects.toThrow(
      /webgpu, 0\.6\.1 or later.*npm install webgpu@latest.*Found webgpu 0\.6\.0/
    );
  });
});

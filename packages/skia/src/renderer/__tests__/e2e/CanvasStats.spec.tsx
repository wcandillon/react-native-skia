import React from "react";

import { itRunsE2eOnly } from "../../../__tests__/setup";
import type { CanvasStats } from "../../../views/types";
import { Fill } from "../../components";
import { surface } from "../setup";

describe("Canvas statistics on a device", () => {
  itRunsE2eOnly(
    "reports the frames and buffer of the mounted canvas",
    async () => {
      const read = () =>
        surface.eval((_, ctx) => ctx.getCanvasStats() as CanvasStats);
      const before = await read();
      const image = await surface.draw(<Fill color="#00557a" />);
      const after = await read();
      expect(after.timestamp).toBeGreaterThan(before.timestamp);
      expect(after.frames.presented).toBeGreaterThan(before.frames.presented);
      expect(after.frames.recordingsCompleted).toBeGreaterThan(
        before.frames.recordingsCompleted
      );
      expect(after.frames.timeToFirstFrame).toBeGreaterThanOrEqual(0);
      if (before.frames.timeToFirstFrame !== null) {
        expect(after.frames.timeToFirstFrame).toBe(
          before.frames.timeToFirstFrame
        );
      }
      expect(after.surface).toEqual({
        pixelWidth: image.width(),
        pixelHeight: image.height(),
        format: surface.OS === "android" ? "rgba8unorm" : "bgra8unorm",
        bytesPerBuffer: image.width() * image.height() * 4,
      });
    }
  );
});

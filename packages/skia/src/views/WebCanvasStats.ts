import type { CanvasStats } from "./types";

// The element owns the counters across resizes and renderer replacements.
// The browser handles pacing, so there are no scheduler events to count.
export class WebCanvasStats {
  private mountedAt: number | null = null;
  private timeToFirstFrame: number | null = null;
  private presented = 0;
  private recordingsCompleted = 0;
  private totalRecordingTime = 0;
  private totalSubmissionTime = 0;

  mount() {
    this.mountedAt ??= performance.now();
  }

  record(duration: number) {
    this.recordingsCompleted++;
    this.totalRecordingTime += duration;
  }

  present(start: number) {
    const now = performance.now();
    this.timeToFirstFrame ??= now - (this.mountedAt ?? start);
    this.presented++;
    this.totalSubmissionTime += now - start;
  }

  snapshot(surface: CanvasStats["surface"]): CanvasStats {
    return {
      timestamp: performance.now(),
      frames: {
        timeToFirstFrame: this.timeToFirstFrame,
        presented: this.presented,
        recordingsCompleted: this.recordingsCompleted,
        missedDeadlines: 0,
        deferredPresents: 0,
        totalRecordingTime: this.totalRecordingTime,
        totalSubmissionTime: this.totalSubmissionTime,
      },
      surface,
    };
  }
}

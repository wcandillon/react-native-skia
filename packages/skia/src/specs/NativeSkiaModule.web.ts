/* eslint-disable import/no-anonymous-default-export */
import type {
  SkGraphiteContext,
  SkImage,
  SkPicture,
  SkRect,
} from "../skia/types";
import { JsiSkPictureRecorder } from "../skia/web/JsiSkPictureRecorder";
import { getWebContext } from "../views/SkiaWebRenderer";
import type { CanvasStats, ISkiaViewApi } from "../views/types";
import { WebCanvasStats } from "../views/WebCanvasStats";

/** What the web view registers under its native id. */
export interface SkiaWebViewHandle {
  /**
   * Shows a picture, the frame of a <Canvas>, which the view owns from then
   * on: it disposes it when it shows another one or goes away.
   */
  setPicture(picture: SkPicture, recordingTime?: number): void;
  getStats(): CanvasStats;
  /** The recording side of the view, see SkiaGraphiteView. */
  getContext(): SkGraphiteContext;
  getSize(): { width: number; height: number };
  redraw(): void;
  makeImageSnapshot(rect?: SkRect): SkImage | null;
  measure(
    callback: (
      x: number,
      y: number,
      width: number,
      height: number,
      pageX: number,
      pageY: number
    ) => void
  ): void;
  measureInWindow(
    callback: (x: number, y: number, width: number, height: number) => void
  ): void;
}

/**
 * A picture of the view's own, which draws the given one: a native view holds
 * a reference to the picture it shows, and the container disposes its own
 * once the next frame replaces it or the scene unmounts (an Activity that
 * gets hidden), while the view keeps showing it. The new picture refs the
 * given one rather than copies it.
 */
const ownPicture = (picture: SkPicture) => {
  const recorder = new JsiSkPictureRecorder(getWebContext());
  recorder.beginRecording().drawPicture(picture);
  const own = recorder.finishRecordingAsPicture();
  recorder.dispose();
  return own;
};

export type ISkiaViewApiWeb = ISkiaViewApi & {
  nextNativeId: number;
  views: Record<string, SkiaWebViewHandle>;
  deferredPictures: Record<
    string,
    { picture: SkPicture; recordingTime: number }
  >;
  unregisteredViews: Set<string>;
  registerView(nativeId: string, view: SkiaWebViewHandle): void;
  unregisterView(nativeId: string): void;
};

global.SkiaViewApi = {
  nextNativeId: 1000,
  allocateNativeID() {
    return this.nextNativeId++;
  },
  views: {},
  deferredPictures: {},
  unregisteredViews: new Set<string>(),
  web: true,
  registerView(nativeId: string, view: SkiaWebViewHandle) {
    this.unregisteredViews.delete(nativeId);
    // Maybe a picture for this view was already set
    const deferred = this.deferredPictures[nativeId];
    if (deferred) {
      view.setPicture(deferred.picture, deferred.recordingTime);
      delete this.deferredPictures[nativeId];
    }
    this.views[nativeId] = view;
  },
  unregisterView(nativeId: string) {
    // Views must be removed on unmount: the handle's closures capture the
    // canvas element, so a stale entry retains the whole detached DOM tree.
    this.unregisteredViews.add(nativeId);
    delete this.views[nativeId];
    this.deferredPictures[nativeId]?.picture.dispose();
    delete this.deferredPictures[nativeId];
  },
  setJSIProperty(
    nativeId: number,
    name: string,
    value: unknown,
    recordingTime = 0
  ) {
    if (name === "picture") {
      const picture = value as SkPicture;
      const id = `${nativeId}`;
      const view = this.views[id];
      if (view) {
        view.setPicture(ownPicture(picture), recordingTime);
      } else if (!this.unregisteredViews.has(id)) {
        this.deferredPictures[id]?.picture.dispose();
        this.deferredPictures[id] = {
          picture: ownPicture(picture),
          recordingTime,
        };
      }
      // Otherwise the view has unmounted (e.g. a trailing animation frame):
      // drop the picture instead of deferring it for an id that will never
      // register again, which would retain it forever.
    }
  },
  getStats(nativeId: number) {
    return (
      this.views[nativeId]?.getStats() ?? new WebCanvasStats().snapshot(null)
    );
  },
  size(nativeId: number) {
    if (this.views[`${nativeId}`]) {
      return this.views[`${nativeId}`].getSize();
    } else {
      return { width: 0, height: 0 };
    }
  },
  requestRedraw(nativeId: number) {
    // The view may already have unmounted (e.g. a trailing animation frame).
    this.views[`${nativeId}`]?.redraw();
  },
  applyUpdates() {
    // Web canvases are driven from JS (see Container.web.ts); there is no
    // view-owned recorder to update.
  },
  makeImageSnapshot(nativeId: number, rect?: SkRect) {
    const view = this.views[`${nativeId}`];
    if (!view) {
      throw new Error(
        `Cannot make image snapshot: view with nativeID ${nativeId} is not registered (it may have unmounted)`
      );
    }
    return view.makeImageSnapshot(rect);
  },
  makeGraphiteContext(nativeId: number) {
    const view = this.views[`${nativeId}`];
    if (!view) {
      throw new Error(
        `Cannot make a Graphite context: no view with nativeID ${nativeId} is mounted`
      );
    }
    return view.getContext();
  },
  destroyGraphiteContext() {
    // The web view owns its context and lets go of it when it unregisters.
  },
} as ISkiaViewApiWeb;

// eslint-disable-next-line import/no-default-export
export default {};

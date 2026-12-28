package com.reactnative.skia;

import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Display;
import android.view.Surface;
import android.view.View;

import androidx.annotation.Nullable;
import androidx.annotation.RequiresApi;

/**
 * Votes the display's refresh rate for a canvas while it animates.
 *
 * A SurfaceView is composited in a layer of its own, outside the window that
 * votes for the app's views, and a TextureView is drawn into a window that may
 * not vote at all (see WindowFrameRateLayer), so SurfaceFlinger picks the
 * refresh rate from the present history alone: a canvas drawing every frame on
 * a display idling at 60 Hz looks like 60 Hz content and never gets more. Since
 * Android 11 a layer can say what it wants with a frame rate. Once the canvas
 * presents frames back to back, this asks for the highest rate the display can
 * switch to seamlessly, as the window does for its own views, and takes the
 * vote back once the animation stops, whether the canvas stops drawing or
 * drops back to a few redraws a second: a layer with a vote counts as active
 * for SurfaceFlinger even when it no longer draws.
 *
 * The present thread only notes when the canvas animated. Everything else is
 * on the main thread, where update() casts the vote the canvas should have now
 * and runs again for as long as it animates: running it late, or once more than
 * needed, does no harm, and a vote that could not be cast is tried again.
 */
final class SurfaceFrameRateVote {
    /** What the vote is cast on. Main thread. */
    interface Layer {
        /**
         * Makes this frame rate the vote, or withdraws the vote (0). Called
         * again and again with the same rate while the canvas animates.
         */
        void setFrameRate(float frameRate);
    }

    /**
     * The layer of a SurfaceView: its surface. This form only switches when the
     * display can do so seamlessly, like the vote a window casts for its own
     * views: a canvas animation is not worth a blank screen.
     */
    @RequiresApi(Build.VERSION_CODES.R)
    private static final class SurfaceLayer implements Layer {
        private final Surface mSurface;
        private float mFrameRate = 0;

        SurfaceLayer(Surface surface) {
            mSurface = surface;
        }

        @Override
        public void setFrameRate(float frameRate) {
            if (frameRate == mFrameRate || !mSurface.isValid()) {
                return;
            }
            mSurface.setFrameRate(frameRate, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
            mFrameRate = frameRate;
        }
    }

    private static final String TAG = "SurfaceFrameRateVote";

    // Presents this close together are an animation (faster than 40 fps). The
    // threshold is absolute rather than relative to the current refresh rate,
    // so that a canvas that only manages 60 fps at 120 Hz keeps its vote rather
    // than oscillating between the two rates. A clock or a progress indicator
    // that redraws a few times a second never votes.
    private static final long ANIMATING_INTERVAL_NANOS = 25_000_000L;

    // The vote is taken back once the canvas has not animated (no two presents
    // within ANIMATING_INTERVAL_NANOS) for this long. Measured from the last
    // back-to-back present rather than the last present, so that a canvas that
    // slows down to a few redraws a second lets the vote lapse like one that
    // stops drawing.
    private static final long IDLE_AFTER_NANOS = 500_000_000L;

    private final View mView;
    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private final Runnable mUpdate = this::update;

    // Set on the main thread; the present thread only looks whether there is one.
    @Nullable
    private volatile Layer mLayer;

    // Shared with the present thread, under the lock.
    private boolean mUpdatePending = false;
    // 0 before the first present on the surface.
    private long mLastPresentNanos = 0;
    // The last present that followed its predecessor within
    // ANIMATING_INTERVAL_NANOS; 0 until the first.
    private long mLastAnimatingNanos = 0;

    /** The view the surface belongs to; its display decides the rate to ask for. */
    SurfaceFrameRateVote(View view) {
        mView = view;
    }

    /** The surface of a SurfaceView was created: it is voted on until detach(). */
    void attach(Surface surface) {
        detach();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            mLayer = new SurfaceLayer(surface);
        }
    }

    /** The TextureView can draw: its window is voted on until detach(). */
    void attachToWindow() {
        detach();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            mLayer = new WindowFrameRateLayer(mView);
        }
    }

    /** A frame was presented on the surface. Present thread. */
    synchronized void onFramePresented() {
        if (mLayer == null) {
            return;
        }
        long now = System.nanoTime();
        boolean animating = mLastPresentNanos != 0 && now - mLastPresentNanos <= ANIMATING_INTERVAL_NANOS;
        mLastPresentNanos = now;
        if (!animating) {
            return;
        }
        mLastAnimatingNanos = now;
        if (!mUpdatePending) {
            mUpdatePending = true;
            mHandler.post(mUpdate);
        }
    }

    /** The surface is going away (it is still valid here) or the view left its window. */
    void detach() {
        synchronized (this) {
            mLastPresentNanos = 0;
            mLastAnimatingNanos = 0;
        }
        update();
        mLayer = null;
    }

    /**
     * Casts the vote the canvas should have now, and runs again while it
     * animates. Main thread; to call when something the vote depends on changed
     * and cannot wait for the next run.
     */
    void update() {
        Layer layer = mLayer;
        boolean animating;
        synchronized (this) {
            mHandler.removeCallbacks(mUpdate);
            long idleNanos = System.nanoTime() - mLastAnimatingNanos;
            animating = layer != null && mLastAnimatingNanos != 0 && idleNanos < IDLE_AFTER_NANOS;
            mUpdatePending = animating;
            if (animating) {
                long delayNanos = IDLE_AFTER_NANOS - idleNanos;
                mHandler.postDelayed(mUpdate, (delayNanos + 999_999) / 1_000_000);
            }
        }
        if (layer == null) {
            return;
        }
        try {
            layer.setFrameRate(animating ? resolveMaxRefreshRate() : 0);
        } catch (RuntimeException e) {
            // Surface.OutOfResourcesException included.
            Log.w(TAG, "Could not change the refresh rate vote", e);
        }
    }

    // The highest rate a seamless switch from the current mode can reach, which
    // is all the vote may ask for. Resolved at each update, so that it follows
    // the display the view is on.
    private float resolveMaxRefreshRate() {
        Display display = mView.getDisplay();
        if (display == null) {
            return 0f;
        }
        Display.Mode current = display.getMode();
        float maxRefreshRate = current.getRefreshRate();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            for (float refreshRate : current.getAlternativeRefreshRates()) {
                maxRefreshRate = Math.max(maxRefreshRate, refreshRate);
            }
        } else {
            // Android 11 does not tell which modes are a seamless switch away:
            // the ones at the current resolution usually are.
            for (Display.Mode mode : display.getSupportedModes()) {
                if (mode.getPhysicalWidth() == current.getPhysicalWidth()
                        && mode.getPhysicalHeight() == current.getPhysicalHeight()) {
                    maxRefreshRate = Math.max(maxRefreshRate, mode.getRefreshRate());
                }
            }
        }
        return maxRefreshRate;
    }
}

package com.reactnative.skia;

import android.graphics.Canvas;
import android.graphics.PixelFormat;
import android.graphics.PorterDuff;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.AttachedSurfaceControl;
import android.view.Surface;
import android.view.SurfaceControl;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;

import androidx.annotation.Nullable;
import androidx.annotation.RequiresApi;

import java.util.Map;
import java.util.WeakHashMap;

/**
 * Where the canvases on a TextureView vote (see SurfaceFrameRateVote).
 *
 * A TextureView is drawn into its window, and nothing public votes on the
 * window's own layer but the window's preferred refresh rate, which is the
 * app's to set. View.setRequestedFrameRate is ignored by the displays that do
 * not vary their refresh rate (the Galaxy S25). Without a vote,
 * SurfaceFlinger goes by the frames the window presented: a canvas animating at
 * 60 fps is 60 Hz content, the app then gets every other vsync of a 120 Hz
 * display, and can never draw more. So the vote is cast on a layer of our own,
 * a transparent pixel in the window: SurfaceFlinger counts the votes of the
 * layers in a window for the window.
 *
 * There is one per window, whatever the number of canvases, for as long as one
 * of them votes. Main thread, except setFrameRate.
 */
@RequiresApi(Build.VERSION_CODES.S)
final class WindowFrameRateLayer implements SurfaceFrameRateVote.Layer {
    private static final String TAG = "WindowFrameRateLayer";

    /** By the root view of the window. */
    private static final Map<View, Pixel> sPixels = new WeakHashMap<>();

    private final View mView;
    private final Handler mHandler = new Handler(Looper.getMainLooper());
    /** The root view of the window this votes in, while it does. */
    @Nullable
    private View mRoot;

    WindowFrameRateLayer(View view) {
        mView = view;
    }

    @Override
    public boolean isValid() {
        return true;
    }

    /** Any thread: the votes are cast in the order they come. */
    @Override
    public void setFrameRate(float frameRate) {
        if (Looper.myLooper() == Looper.getMainLooper()) {
            apply(frameRate);
        } else {
            mHandler.post(() -> apply(frameRate));
        }
    }

    private void apply(float frameRate) {
        withdraw();
        // The view may have left its window since the frame was presented.
        if (frameRate <= 0 || !mView.isAttachedToWindow()) {
            return;
        }
        View root = mView.getRootView();
        if (hasPreference(root)) {
            return;
        }
        try {
            Pixel pixel = sPixels.get(root);
            if (pixel == null) {
                AttachedSurfaceControl window = mView.getRootSurfaceControl();
                if (window == null) {
                    return;
                }
                pixel = Pixel.create(window, frameRate);
                if (pixel == null) {
                    return;
                }
                sPixels.put(root, pixel);
            }
            pixel.voters++;
            mRoot = root;
        } catch (RuntimeException e) {
            // Surface.OutOfResourcesException included.
            Log.w(TAG, "Could not vote the refresh rate, leaving it to the display", e);
        }
    }

    private void withdraw() {
        if (mRoot == null) {
            return;
        }
        Pixel pixel = sPixels.get(mRoot);
        if (pixel != null && --pixel.voters == 0) {
            sPixels.remove(mRoot);
            pixel.release();
        }
        mRoot = null;
    }

    /** Whether the app chose the refresh rate of the window. */
    private static boolean hasPreference(View root) {
        ViewGroup.LayoutParams params = root.getLayoutParams();
        if (!(params instanceof WindowManager.LayoutParams)) {
            return false;
        }
        WindowManager.LayoutParams window = (WindowManager.LayoutParams) params;
        return window.preferredRefreshRate != 0 || window.preferredDisplayModeId != 0;
    }

    /** The layer. It needs a buffer: SurfaceFlinger ignores the votes of a layer it does not show. */
    private static final class Pixel {
        int voters = 0;
        private final SurfaceControl mLayer;
        private final Surface mSurface;

        private Pixel(SurfaceControl layer, Surface surface) {
            mLayer = layer;
            mSurface = surface;
        }

        /** Returns null when the window has no surface to put it in. */
        @Nullable
        static Pixel create(AttachedSurfaceControl window, float frameRate) {
            SurfaceControl layer = new SurfaceControl.Builder()
                    .setName("SkiaFrameRateVote")
                    .setBufferSize(1, 1)
                    .setFormat(PixelFormat.TRANSLUCENT)
                    .build();
            Surface surface = new Surface(layer);
            Pixel pixel = new Pixel(layer, surface);
            boolean created = false;
            try (SurfaceControl.Transaction transaction = window.buildReparentTransaction(layer)) {
                if (transaction == null) {
                    return null;
                }
                Canvas canvas = surface.lockCanvas(null);
                canvas.drawColor(0, PorterDuff.Mode.CLEAR);
                surface.unlockCanvasAndPost(canvas);
                transaction.setVisibility(layer, true)
                        .setFrameRate(layer, frameRate, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT)
                        .apply();
                created = true;
                return pixel;
            } finally {
                if (!created) {
                    pixel.release();
                }
            }
        }

        void release() {
            // Taken off the window, or it would stay there until it is collected.
            try (SurfaceControl.Transaction transaction = new SurfaceControl.Transaction()) {
                transaction.reparent(mLayer, null).apply();
            }
            mSurface.release();
            mLayer.release();
        }
    }
}

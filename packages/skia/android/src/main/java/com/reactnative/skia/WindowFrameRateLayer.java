package com.reactnative.skia;

import android.graphics.Canvas;
import android.graphics.PixelFormat;
import android.graphics.PorterDuff;
import android.os.Build;
import android.view.AttachedSurfaceControl;
import android.view.Surface;
import android.view.SurfaceControl;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;

import androidx.annotation.Nullable;
import androidx.annotation.RequiresApi;

import java.util.HashMap;
import java.util.HashSet;
import java.util.Map;
import java.util.Set;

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
 * a transparent patch in the window: SurfaceFlinger counts the votes of the
 * layers in a window for the window.
 *
 * SurfaceFlinger weighs a vote by the share of the display its layer covers, and
 * takes scores that are close for equal, the lowest rate then wins: on a Pixel 8,
 * a layer of 16 pixels a side or less held the app at 20 Hz, below what it gets
 * without a vote. Hence the size of the patch.
 *
 * There is one per window, whatever the number of canvases, for as long as one
 * of them votes. Main thread.
 */
@RequiresApi(Build.VERSION_CODES.S)
final class WindowFrameRateLayer implements SurfaceFrameRateVote.Layer {
    /** In pixels. 32 is enough on a Pixel 8 (1080 x 2400); the rest is for larger displays. */
    private static final int PATCH_SIZE = 128;

    /**
     * By the root view of the window. An entry holds on to its window, and goes
     * with its last voter: at the latest half a second after it animated.
     */
    private static final Map<View, Patch> sPatches = new HashMap<>();

    private final View mView;
    /** The root view of the window this votes in, while it does. */
    @Nullable
    private View mRoot;

    WindowFrameRateLayer(View view) {
        mView = view;
    }

    @Override
    public void setFrameRate(float frameRate) {
        View root = frameRate > 0 ? findRoot() : null;
        if (root != mRoot) {
            withdraw();
        }
        if (root != null) {
            vote(root, frameRate);
        }
    }

    /**
     * The root view of the window to vote in, or null when there is none to
     * vote in now. The surface of a window goes when the window is hidden, and
     * the patch in it with it: the vote is cast again in the next one.
     */
    @Nullable
    private View findRoot() {
        if (!mView.isAttachedToWindow() || mView.getWindowVisibility() != View.VISIBLE) {
            return null;
        }
        View root = mView.getRootView();
        return hasPreference(root) ? null : root;
    }

    private void vote(View root, float frameRate) {
        Patch patch = sPatches.get(root);
        if (patch == null) {
            AttachedSurfaceControl window = mView.getRootSurfaceControl();
            patch = window == null ? null : Patch.create(window, frameRate);
            if (patch == null) {
                // The window has no surface yet: the next update tries again.
                return;
            }
            sPatches.put(root, patch);
        }
        patch.setFrameRate(frameRate);
        patch.voters.add(this);
        mRoot = root;
    }

    private void withdraw() {
        if (mRoot == null) {
            return;
        }
        Patch patch = sPatches.get(mRoot);
        if (patch != null) {
            patch.voters.remove(this);
            if (patch.voters.isEmpty()) {
                sPatches.remove(mRoot);
                patch.release();
            }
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
    private static final class Patch {
        final Set<WindowFrameRateLayer> voters = new HashSet<>();
        private final SurfaceControl mLayer;
        private final Surface mSurface;
        private float mFrameRate;

        private Patch(SurfaceControl layer, Surface surface, float frameRate) {
            mLayer = layer;
            mSurface = surface;
            mFrameRate = frameRate;
        }

        /** Returns null when the window has no surface to put it in. */
        @Nullable
        static Patch create(AttachedSurfaceControl window, float frameRate) {
            SurfaceControl layer = new SurfaceControl.Builder()
                    .setName("SkiaFrameRateVote")
                    .setBufferSize(PATCH_SIZE, PATCH_SIZE)
                    .setFormat(PixelFormat.TRANSLUCENT)
                    .build();
            Surface surface = new Surface(layer);
            Patch patch = new Patch(layer, surface, frameRate);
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
                return patch;
            } finally {
                if (!created) {
                    patch.release();
                }
            }
        }

        /** The display changed, or what it can do. */
        void setFrameRate(float frameRate) {
            if (frameRate == mFrameRate) {
                return;
            }
            try (SurfaceControl.Transaction transaction = new SurfaceControl.Transaction()) {
                transaction.setFrameRate(mLayer, frameRate, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT)
                        .apply();
            }
            mFrameRate = frameRate;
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

package com.reactnative.skia;

import android.graphics.SurfaceTexture;

import androidx.annotation.Nullable;

import java.util.ArrayList;

/**
 * The SurfaceTextures of the TextureViews that went, each with the native
 * window parked over it (see RNSkWindowSurface::park): the swapchain and its
 * buffers, already made. A canvas that mounts at the size of one takes it
 * (see SkiaView.adoptParkedSurface) rather than have the platform and the
 * GPU driver make another, which is most of what a canvas waits for before
 * its first frame once the process has drawn one.
 *
 * A parked window holds its buffers, so only a few are kept; the oldest goes
 * first. Put and released on the present thread, taken on the main thread.
 */
final class ParkedSurfaces {
    static final class Entry {
        final SurfaceTexture texture;
        final int width;
        final int height;
        final long token;

        Entry(SurfaceTexture texture, int width, int height, long token) {
            this.texture = texture;
            this.width = width;
            this.height = height;
            this.token = token;
        }
    }

    private static final int MAX_PARKED = 4;

    private static final ArrayList<Entry> sEntries = new ArrayList<>();

    private ParkedSurfaces() {
    }

    /** Present thread. */
    static void put(SurfaceTexture texture, int width, int height, long token) {
        Entry evicted = null;
        synchronized (sEntries) {
            sEntries.add(new Entry(texture, width, height, token));
            if (sEntries.size() > MAX_PARKED) {
                evicted = sEntries.remove(0);
            }
        }
        if (evicted != null) {
            SkiaView.releaseParkedSurface(evicted.token);
            evicted.texture.release();
        }
    }

    /** The window parked last at this size, if any. Main thread. */
    @Nullable
    static Entry take(int width, int height) {
        synchronized (sEntries) {
            for (int i = sEntries.size() - 1; i >= 0; i--) {
                Entry entry = sEntries.get(i);
                if (entry.width == width && entry.height == height) {
                    sEntries.remove(i);
                    return entry;
                }
            }
        }
        return null;
    }
}

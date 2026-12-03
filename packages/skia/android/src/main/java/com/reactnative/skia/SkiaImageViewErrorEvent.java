package com.reactnative.skia;

import androidx.annotation.NonNull;

import com.facebook.react.bridge.Arguments;
import com.facebook.react.bridge.WritableMap;
import com.facebook.react.uimanager.events.Event;

final class SkiaImageViewErrorEvent extends Event<SkiaImageViewErrorEvent> {

    static final String EVENT_NAME = "topError";

    private final long mImageId;
    private final String mReason;

    SkiaImageViewErrorEvent(int surfaceId, int viewTag, long imageId, @NonNull String reason) {
        super(surfaceId, viewTag);
        mImageId = imageId;
        mReason = reason;
    }

    @NonNull
    @Override
    public String getEventName() {
        return EVENT_NAME;
    }

    @NonNull
    @Override
    protected WritableMap getEventData() {
        WritableMap data = Arguments.createMap();
        data.putDouble("presentedImageId", mImageId);
        data.putString("reason", mReason);
        return data;
    }
}

package com.reactnative.skia;

import androidx.annotation.NonNull;

import com.facebook.react.bridge.Arguments;
import com.facebook.react.bridge.WritableMap;
import com.facebook.react.uimanager.events.Event;

final class SkiaImageViewLoadEvent extends Event<SkiaImageViewLoadEvent> {

    static final String EVENT_NAME = "topLoad";

    private final long mImageId;

    SkiaImageViewLoadEvent(int surfaceId, int viewTag, long imageId) {
        super(surfaceId, viewTag);
        mImageId = imageId;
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
        return data;
    }
}

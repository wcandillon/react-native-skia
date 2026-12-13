package com.reactnative.skia;

import com.facebook.react.uimanager.ThemedReactContext;
import com.facebook.react.uimanager.annotations.ReactProp;
import com.facebook.react.views.view.ReactViewGroup;
import com.facebook.react.views.view.ReactViewManager;

import androidx.annotation.NonNull;

import java.util.Collections;
import java.util.HashMap;
import java.util.Map;

/**
 * The props reach the view through their @ReactProp setters, ReactViewManager's
 * own (overflow, borders, the border radius) among them, rather than through
 * the codegen delegate, which takes every prop and drops those.
 */
public class SkiaImageViewManager extends ReactViewManager {

    @NonNull
    @Override
    public String getName() {
        return "SkiaImageView";
    }

    @NonNull
    @Override
    public SkiaImageView createViewInstance(@NonNull ThemedReactContext reactContext) {
        return new SkiaImageView(reactContext);
    }

    @ReactProp(name = "presentedImageId")
    public void setPresentedImageId(SkiaImageView view, double value) {
        view.setPresentedImageId((long) value);
    }

    // Fabric hands each view its content insets, its padding and border, here.
    @Override
    public void setPadding(@NonNull ReactViewGroup view, int left, int top, int right, int bottom) {
        ((SkiaImageView) view).setContentInsets(left, top, right, bottom);
    }

    // The native view config names the view's events as codegen's static one does.
    @NonNull
    @Override
    public Map<String, Object> getExportedCustomDirectEventTypeConstants() {
        Map<String, Object> inherited = super.getExportedCustomDirectEventTypeConstants();
        Map<String, Object> constants = inherited == null ? new HashMap<>() : inherited;
        constants.put(SkiaImageViewLoadEvent.EVENT_NAME, Collections.singletonMap("registrationName", "onLoad"));
        constants.put(SkiaImageViewErrorEvent.EVENT_NAME, Collections.singletonMap("registrationName", "onError"));
        return constants;
    }

    // React drops the view for good: it stops observing its image, whose
    // bitmap the store keeps until JS releases the image.
    @Override
    public void onDropViewInstance(@NonNull ReactViewGroup view) {
        super.onDropViewInstance(view);
        ((SkiaImageView) view).setPresentedImageId(0);
    }
}

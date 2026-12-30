#import <QuartzCore/CATransaction.h>

#import "RNSkiaModule.h"
#import "SkiaUIView.h"

#include <utility>
#include <vector>

#import "RNSkManager.h"

@implementation SkiaUIView {
  std::shared_ptr<RNSkBaseAppleView> _impl;
  // Owned by the module (see finalizeUpdates:). A view can outlive its
  // manager: on a reload the module is invalidated on the JS thread while
  // Fabric still holds the views of the old bundle, which it deallocates
  // afterwards on the main thread. The weak reference makes that late
  // unregistration a no-op, and a concurrent one keep the manager alive for
  // the duration of the call.
  std::weak_ptr<RNSkia::RNSkManager> _manager;
  std::function<std::shared_ptr<RNSkBaseAppleView>(
      std::shared_ptr<RNSkia::RNSkPlatformContext>)>
      _factory;
  bool _debugMode;
  bool _opaque;
  bool _useP3ColorSpace;
  bool _highBitDepth;
  size_t _nativeId;
}

#pragma mark Initialization and destruction

- (void)initCommon:(std::shared_ptr<RNSkia::RNSkManager>)manager
           factory:(std::function<std::shared_ptr<RNSkBaseAppleView>(
                        std::shared_ptr<RNSkia::RNSkPlatformContext>)>)factory {
  _manager = manager;
  _nativeId = 0;
  _debugMode = false;
  _factory = factory;
}

#pragma mark Lifecycle

#if !TARGET_OS_OSX
- (void)willMoveToSuperview:(UIView *)newSuperView {
#else
- (void)viewWillMoveToSuperview:(NSView *)newSuperView {
#endif // !TARGET_OS_OSX
  if (newSuperView != nullptr) {
    // Create implementation view when the parent view is set
    auto manager = _manager.lock();
    if (_impl == nullptr && manager != nullptr) {
      _impl = _factory(manager->getPlatformContext());
      if (_impl == nullptr) {
        throw std::runtime_error(
            "Expected Skia view implementation, got nullptr.");
      }
      [self.layer addSublayer:_impl->getLayer()];
      if (_nativeId != 0) {
        manager->setSkiaView(_nativeId, _impl->getDrawView());
      }
      _impl->getDrawView()->setShowDebugOverlays(_debugMode);
      _impl->setUseP3ColorSpace(_useP3ColorSpace);
      _impl->setHighBitDepth(_highBitDepth);
    }
  }
}

- (void)removeFromSuperview {
  // Cleanup when removed from view hierarchy
  if (_impl != nullptr) {
    [_impl->getLayer() removeFromSuperlayer];

    auto manager = _manager.lock();
    if (_nativeId != 0 && manager != nullptr) {
      manager->detachSkiaView(_nativeId, _impl->getDrawView().get());
    }

    _impl = nullptr;
  }

  [super removeFromSuperview];
}

- (void)dealloc {
  [self unregisterView];
}

- (void)prepareForRecycle {
  [super prepareForRecycle];
  [self unregisterView];
}

- (void)finalizeUpdates:(RNComponentViewUpdateMask)updateMask {
  [super finalizeUpdates:updateMask];
  if (updateMask == RNComponentViewUpdateMaskAll) {
    // this flag is only set when the view is inserted and we want to set the
    // manager here since the view could be recycled or the app could be
    // refreshed and we would have a stale manager then
    _manager = [RNSkiaModule latestActiveSkManager];
  }
}

- (void)unregisterView {
  auto manager = _manager.lock();
  if (manager != nullptr && _nativeId != 0) {
    manager->unregisterSkiaView(
        _nativeId, _impl != nullptr ? _impl->getDrawView().get() : nullptr);
  }
}

#pragma Render

- (void)drawRect:(CGRect)rect {
  // We override drawRect to ensure we to direct rendering when the
  // underlying OS view needs to render:
  if (_impl != nullptr) {
    _impl->getDrawView()->redraw();
  }
}

#pragma mark Layout

- (void)layoutSubviews {
  [super layoutSubviews];
  if (_impl != nullptr) {
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _impl->setSize(self.bounds.size.width, self.bounds.size.height);
    [CATransaction commit];
  }
}

#pragma mark Properties

- (void)setDebugMode:(bool)debugMode {
  _debugMode = debugMode;
  if (_impl != nullptr) {
    _impl->getDrawView()->setShowDebugOverlays(debugMode);
  }
}

- (void)setOpaque:(bool)opaque {
  _opaque = opaque;
}

- (void)setNativeId:(size_t)nativeId {
  _nativeId = nativeId;

  auto manager = _manager.lock();
  if (_impl != nullptr && manager != nullptr) {
    manager->registerSkiaView(nativeId, _impl->getDrawView());
  }
}

- (void)setUseP3ColorSpace:(bool)useP3ColorSpace {
  _useP3ColorSpace = useP3ColorSpace;
  if (_impl != nullptr) {
    _impl->setUseP3ColorSpace(_useP3ColorSpace);
  }
}

- (void)setHighBitDepth:(bool)highBitDepth {
  _highBitDepth = highBitDepth;
  if (_impl != nullptr) {
    _impl->setHighBitDepth(_highBitDepth);
  }
}

#pragma mark External API

- (std::shared_ptr<RNSkBaseAppleView>)impl {
  return _impl;
}

@end

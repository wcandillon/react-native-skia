#pragma once

#include <memory>
#include <utility>
#include <variant>

#include <jsi/jsi.h>

#include "JsiSkAnimatedImage.h"
#include "JsiSkConverters.h"
#include "JsiSkData.h"
#include "JsiSkNativeObjects.h"
#include "SkiaErrors.h"
#include "jsi/JsiPromises.h"
#include "jsi/NamedError.h"
#include "rnskia/RNSkAsync.h"
#include "rnskia/RNSkWorker.h"

namespace RNSkia {

namespace jsi = facebook::jsi;

class JsiSkAnimatedImageFactory
    : public JsiSkNativeObject<JsiSkAnimatedImageFactory> {
public:
  static constexpr const char *CLASS_NAME = "AnimatedImageFactory";

  std::shared_ptr<JsiSkAnimatedImage> MakeFromEncoded(sk_sp<SkData> data) {
    auto codec = SkAndroidCodec::MakeFromData(data);
    auto image = SkAnimatedImage::Make(std::move(codec));
    if (image == nullptr) {
      throw SkiaErrors::decode("AnimatedImage.MakeFromEncoded: the data is not "
                               "an image format Skia can decode",
                               "animated-image");
    }
    return std::make_shared<JsiSkAnimatedImage>(getContext(), std::move(image));
  }

  // Decodes on the worker thread, the first frame included. Rejects with a
  // SkiaDecodeError when the bytes are not an image Skia can decode.
  JSI_HOST_FUNCTION(MakeFromEncodedAsync) {
    auto data = JsiSkData::fromValue(runtime, arguments[0]);
    auto context = getContext();
    return RNSkAsync::run(
        runtime, context,
        [data = std::move(data), context](RNSkAsync::Complete complete) {
          RNSkWorker::getInstance().post([=]() {
            auto image =
                SkAnimatedImage::Make(SkAndroidCodec::MakeFromData(data));
            complete([context, image = std::move(image)](
                         jsi::Runtime &runtime, RNSkAsync::Promise &promise) {
              if (image == nullptr) {
                throw RNJsi::decodeError("Could not decode the animated image",
                                         "animated-image");
              }
              promise.resolve(makeJsiObject(
                  runtime,
                  std::make_shared<JsiSkAnimatedImage>(context, image)));
            });
          });
        });
  }

  size_t getMemoryPressure() override { return 1024; }

  static void definePrototype(jsi::Runtime &runtime, jsi::Object &prototype) {
    installMethod(runtime, prototype, "MakeFromEncoded",
                  &JsiSkAnimatedImageFactory::MakeFromEncoded);
    installHostMethod(runtime, prototype, "MakeFromEncodedAsync",
                      &JsiSkAnimatedImageFactory::MakeFromEncodedAsync);
  }

  explicit JsiSkAnimatedImageFactory(
      std::shared_ptr<RNSkPlatformContext> context)
      : JsiSkNativeObject<JsiSkAnimatedImageFactory>(std::move(context)) {}
};

} // namespace RNSkia

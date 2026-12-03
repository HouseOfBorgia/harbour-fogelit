#ifndef LITERT_SAILFISH_KIT_LITERT_RUNTIME_H
#define LITERT_SAILFISH_KIT_LITERT_RUNTIME_H

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

/*
 * Reusable, app-facing wrapper around the Sailfish OS aarch64 LiteRT port.
 *
 * The LiteRT headers stay out of this header via the pimpl, so consuming apps
 * can remain at C++17 with Qt 5. Define LITERT_NO_ABSL before including any
 * LiteRT header; the qmake .pri does this automatically.
 */
namespace litertkit {

// One element-wise float custom op. Used for models whose TFLite export needs
// a small Flex op without enabling the whole Flex delegate.
struct CustomOp {
    std::string name;
    int version = 1;
    std::function<void(const float *in, float *out, std::size_t count)> transform;
};

// Convenience for the official BirdNET Geomodel export, which uses FlexErf.
CustomOp flexErfOp();

struct Options {
    int threads = 1;                     // clamped to 1..4
    int outputIndex = -1;                // -1 = pick largest float32 output
    std::vector<CustomOp> customOps;
};

class LiteRtRuntime
{
public:
    LiteRtRuntime();
    ~LiteRtRuntime();

    LiteRtRuntime(const LiteRtRuntime &) = delete;
    LiteRtRuntime &operator=(const LiteRtRuntime &) = delete;

    bool initialize(const std::string &modelPath,
                    const std::vector<int> &inputShape,
                    std::string *error = nullptr,
                    const Options &options = Options());

    bool ready() const;
    std::string runtimeVersion() const;

    std::size_t inputElements() const;
    std::size_t outputElements() const;
    int outputIndex() const;

    // Input must point to inputElements() float values. Output is one flat
    // float vector from the selected output tensor.
    std::vector<float> predict(const float *input,
                               std::size_t count,
                               std::string *error = nullptr) const;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace litertkit

#endif // LITERT_SAILFISH_KIT_LITERT_RUNTIME_H

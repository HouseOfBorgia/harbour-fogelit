#include "litertbackend.h"

// LiteRT's C++ wrapper uses std::span in this mode, so no Abseil is needed by
// consumers of libLiteRt. The define must be visible before the LiteRT headers.
#ifndef LITERT_NO_ABSL
#define LITERT_NO_ABSL
#endif

#include <array>
#include <cmath>
#include <cstring>
#include <utility>

#include "litert/c/litert_common.h"
#include "litert/cc/litert_common.h"
#include "litert/cc/litert_compiled_model.h"
#include "litert/cc/litert_custom_op_kernel.h"
#include "litert/cc/litert_element_type.h"
#include "litert/cc/litert_environment.h"
#include "litert/cc/litert_environment_options.h"
#include "litert/cc/litert_expected.h"
#include "litert/cc/litert_layout.h"
#include "litert/cc/litert_options.h"
#include "litert/cc/litert_ranked_tensor_type.h"
#include "litert/cc/litert_tensor_buffer.h"

namespace {

// The official BirdNET Geomodel exports GELU via TensorFlow's FlexErf op.
// Our source-built LiteRT runtime intentionally excludes the full Flex
// delegate, so register this one-op kernel for the small Geomodel instance.
class FlexErfKernel : public litert::CustomOpKernel
{
public:
    const std::string &OpName() const override { return m_name; }
    int OpVersion() const override { return 1; }

    litert::Expected<void> Init(const void *, std::size_t) override
    {
        return {};
    }

    litert::Expected<void> GetOutputLayouts(
        const std::vector<litert::Layout> &inputLayouts,
        std::vector<litert::Layout> &outputLayouts) override
    {
        if (inputLayouts.size() != 1 || outputLayouts.size() != 1) {
            return litert::Unexpected(litert::Status::kErrorInvalidArgument,
                                      "FlexErf expects one input and one output");
        }
        outputLayouts[0] = inputLayouts[0];
        return {};
    }

    litert::Expected<void> Run(
        const std::vector<litert::TensorBuffer> &inputs,
        std::vector<litert::TensorBuffer> &outputs) override
    {
        if (inputs.size() != 1 || outputs.size() != 1) {
            return litert::Unexpected(litert::Status::kErrorInvalidArgument,
                                      "FlexErf expects one input and one output");
        }

        LITERT_ASSIGN_OR_RETURN(auto outputType, outputs.at(0).TensorType());
        LITERT_ASSIGN_OR_RETURN(std::size_t count,
                                outputType.Layout().NumElements());
        LITERT_ASSIGN_OR_RETURN(
            auto inputLock,
            litert::TensorBufferScopedLock::Create<float>(
                inputs.at(0), litert::TensorBuffer::LockMode::kRead));
        LITERT_ASSIGN_OR_RETURN(
            auto outputLock,
            litert::TensorBufferScopedLock::Create<float>(
                outputs.at(0), litert::TensorBuffer::LockMode::kWrite));

        const float *in = inputLock.second;
        float *out = outputLock.second;
        for (std::size_t i = 0; i < count; ++i)
            out[i] = static_cast<float>(std::erf(in[i]));

        return {};
    }

    litert::Expected<void> Destroy() override
    {
        return {};
    }

private:
    const std::string m_name = "FlexErf";
};

} // namespace

struct BirdNetLiteRt::Impl
{
    // Declaration order matters: the model must be destroyed before the
    // environment and custom kernels that own its runtime state.
    std::unique_ptr<litert::Environment> env;
    std::unique_ptr<FlexErfKernel> flexErf;
    std::unique_ptr<litert::CompiledModel> compiled;
    std::vector<litert::TensorBuffer> inputs;
    std::vector<litert::TensorBuffer> outputs;
    std::size_t inputSamples = 0;
    std::size_t outputClasses = 0;
    std::size_t outputIndex = 0;
};

BirdNetLiteRt::BirdNetLiteRt() : d(new Impl) {}

BirdNetLiteRt::~BirdNetLiteRt() = default;

static void setError(std::string *error, const std::string &message)
{
    if (error) *error = message;
}

bool BirdNetLiteRt::initialize(const std::string &modelPath,
                               std::size_t inputSamples,
                               std::string *error,
                               int numThreads)
{
    return initializeInternal(modelPath, inputSamples, error, numThreads, false);
}

bool BirdNetLiteRt::initializeWithFlexErf(const std::string &modelPath,
                                           std::size_t inputSamples,
                                           std::string *error,
                                           int numThreads)
{
    return initializeInternal(modelPath, inputSamples, error, numThreads, true);
}

bool BirdNetLiteRt::initializeInternal(const std::string &modelPath,
                                       std::size_t inputSamples,
                                       std::string *error,
                                       int numThreads,
                                       bool withFlexErf)
{
    d->compiled.reset();
    d->inputs.clear();
    d->outputs.clear();
    d->inputSamples = 0;
    d->outputClasses = 0;
    d->outputIndex = 0;
    d->flexErf.reset();
    d->env.reset();

    if (modelPath.empty() || inputSamples == 0) {
        setError(error, "empty LiteRT model path or input size");
        return false;
    }

    std::vector<litert::EnvironmentOptions::Option> envOpts;
    litert::EnvironmentOptions envOptions(
        litert::Span<const litert::EnvironmentOptions::Option>(
            envOpts.data(), envOpts.size()));
    auto envResult = litert::Environment::Create(envOptions);
    if (!envResult) {
        setError(error, "LiteRT environment: " + envResult.Error().Message());
        return false;
    }
    d->env.reset(new litert::Environment(std::move(*envResult)));

    auto optionsResult = litert::Options::Create();
    if (!optionsResult) {
        setError(error, "LiteRT options: " + optionsResult.Error().Message());
        return false;
    }
    litert::Options options = std::move(*optionsResult);
    auto cpuResult = options.SetHardwareAccelerators(litert::HwAccelerators::kCpu);
    if (!cpuResult) {
        setError(error, "LiteRT CPU selection: " + cpuResult.Error().Message());
        return false;
    }

    // One XNNPACK thread by default leaves a core for the GUI on phones.
    // Set [general] inferenceThreads=2..4 if the device has spare cores.
    // The app passes this in so it can be tuned without rebuilding LiteRT.
    const int threads = numThreads < 1 ? 1 : (numThreads > 4 ? 4 : numThreads);
    auto cpuOptionsResult = options.GetCpuOptions();
    if (!cpuOptionsResult) {
        setError(error, "LiteRT CPU options: " + cpuOptionsResult.Error().Message());
        return false;
    }
    auto threadResult = cpuOptionsResult->SetNumThreads(threads);
    if (!threadResult) {
        setError(error, "LiteRT CPU thread count: " + threadResult.Error().Message());
        return false;
    }

    if (withFlexErf) {
        d->flexErf.reset(new FlexErfKernel);
        auto customResult = options.AddCustomOpKernel(*d->flexErf);
        if (!customResult) {
            setError(error, "LiteRT FlexErf registration: " +
                                customResult.Error().Message());
            d->flexErf.reset();
            return false;
        }
    }

    auto modelResult = litert::CompiledModel::Create(*d->env, modelPath, options);
    if (!modelResult) {
        setError(error, "LiteRT model compile: " + modelResult.Error().Message());
        return false;
    }
    d->compiled.reset(new litert::CompiledModel(std::move(*modelResult)));

    // BirdNET+ V3.0 stores a [1,1] placeholder input. It must be resized
    // before buffers are allocated, otherwise MirrorPad in the graph fails.
    std::array<int, 2> shape{{1, static_cast<int>(inputSamples)}};
    auto resizeResult = d->compiled->ResizeInputTensor(
        0, 0, litert::Span<const int>(shape.data(), shape.size()));
    if (!resizeResult) {
        // Some V3 exports serialize a fixed [1,1] placeholder rather than a
        // dynamic dimension; TFLite's non-strict resize is what the verified
        // Python path uses for those files.
        resizeResult = d->compiled->ResizeInputTensorNonStrict(
            0, 0, litert::Span<const int>(shape.data(), shape.size()));
    }
    if (!resizeResult) {
        setError(error, "LiteRT input resize: " + resizeResult.Error().Message());
        d->compiled.reset();
        return false;
    }

    auto inputsResult = d->compiled->CreateInputBuffers(0);
    if (!inputsResult) {
        setError(error, "LiteRT input buffers: " + inputsResult.Error().Message());
        d->compiled.reset();
        return false;
    }
    d->inputs = std::move(*inputsResult);

    auto outputsResult = d->compiled->CreateOutputBuffers(0);
    if (!outputsResult) {
        setError(error, "LiteRT output buffers: " + outputsResult.Error().Message());
        d->inputs.clear();
        d->compiled.reset();
        return false;
    }
    d->outputs = std::move(*outputsResult);

    if (d->inputs.empty()) {
        setError(error, "LiteRT model has no inputs");
        d->outputs.clear();
        d->inputs.clear();
        d->compiled.reset();
        return false;
    }

    auto inputType = d->inputs.at(0).TensorType();
    if (!inputType || inputType->ElementType() != litert::ElementType::Float32) {
        setError(error, "LiteRT input is not float32");
        d->outputs.clear();
        d->inputs.clear();
        d->compiled.reset();
        return false;
    }
    auto inputElements = inputType->Layout().NumElements();
    if (!inputElements || *inputElements != inputSamples) {
        setError(error, "LiteRT input size mismatch: expected " +
                            std::to_string(inputSamples) + ", got " +
                            std::to_string(inputElements ? *inputElements : 0));
        d->outputs.clear();
        d->inputs.clear();
        d->compiled.reset();
        return false;
    }

    // Output 0 is 'predictions' [1,11725] in the V3 model, but pick by size
    // rather than trusting signature order. The other output is embeddings.
    std::size_t best = 0;
    bool found = false;
    for (std::size_t i = 0; i < d->outputs.size(); ++i) {
        auto type = d->outputs[i].TensorType();
        if (!type || type->ElementType() != litert::ElementType::Float32) continue;
        auto elements = type->Layout().NumElements();
        if (elements && *elements > best) {
            best = *elements;
            d->outputIndex = i;
            found = true;
        }
    }
    if (!found) {
        setError(error, "LiteRT model has no float32 classifier output");
        d->outputs.clear();
        d->inputs.clear();
        d->compiled.reset();
        return false;
    }

    d->inputSamples = inputSamples;
    d->outputClasses = best;
    return true;
}

std::vector<float> BirdNetLiteRt::predict(const float *samples,
                                          std::size_t count,
                                          std::string *error) const
{
    std::vector<float> result;
    if (!ready()) {
        setError(error, "LiteRT runtime is not initialised");
        return result;
    }
    if (!samples || count != d->inputSamples) {
        setError(error, "LiteRT input chunk is not " +
                            std::to_string(d->inputSamples) + " samples");
        return result;
    }

    auto write = d->inputs.at(0).Write(
        litert::Span<const float>(samples, count));
    if (!write) {
        setError(error, "LiteRT input write: " + write.Error().Message());
        return result;
    }

    auto run = d->compiled->Run(
        0,
        litert::Span<const litert::TensorBuffer>(d->inputs.data(), d->inputs.size()),
        litert::Span<const litert::TensorBuffer>(d->outputs.data(), d->outputs.size()));
    if (!run) {
        setError(error, "LiteRT inference: " + run.Error().Message());
        return result;
    }

    result.assign(d->outputClasses, 0.0f);
    auto read = d->outputs.at(d->outputIndex).Read(
        litert::Span<float>(result.data(), result.size()));
    if (!read) {
        setError(error, "LiteRT output read: " + read.Error().Message());
        result.clear();
        return result;
    }
    return result;
}

bool BirdNetLiteRt::ready() const
{
    return d->env && d->compiled && !d->inputs.empty() &&
           !d->outputs.empty() && d->inputSamples > 0 && d->outputClasses > 0;
}

std::size_t BirdNetLiteRt::inputSamples() const
{
    return d->inputSamples;
}

std::size_t BirdNetLiteRt::outputClasses() const
{
    return d->outputClasses;
}

std::string BirdNetLiteRt::runtimeVersion() const
{
    return std::string("LiteRT v2.3.2 (source build)");
}

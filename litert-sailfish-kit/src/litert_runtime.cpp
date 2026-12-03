#include "litert_runtime.h"

// Must be visible before the LiteRT headers. The vendored C++ wrapper headers
// then use the local span shim instead of Abseil and std::span.
#ifndef LITERT_NO_ABSL
#define LITERT_NO_ABSL
#endif

#include <cmath>
#include <limits>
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

namespace litertkit {
namespace {

using litertkit::CustomOp;

static void setError(std::string *error, const std::string &message)
{
    if (error) *error = message;
}

class ElementwiseCustomOp : public litert::CustomOpKernel
{
public:
    explicit ElementwiseCustomOp(CustomOp spec) : m_spec(std::move(spec)) {}

    const std::string &OpName() const override { return m_spec.name; }
    int OpVersion() const override { return m_spec.version; }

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
                                      "custom op expects one input and one output");
        }
        outputLayouts[0] = inputLayouts[0];
        return {};
    }

    litert::Expected<void> Run(
            const std::vector<litert::TensorBuffer> &inputs,
            std::vector<litert::TensorBuffer> &outputs) override
    {
        if (!m_spec.transform) {
            return litert::Unexpected(litert::Status::kErrorInvalidArgument,
                                      "custom op has no transform");
        }
        if (inputs.size() != 1 || outputs.size() != 1) {
            return litert::Unexpected(litert::Status::kErrorInvalidArgument,
                                      "custom op expects one input and one output");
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

        m_spec.transform(inputLock.second, outputLock.second, count);
        return {};
    }

    litert::Expected<void> Destroy() override
    {
        return {};
    }

private:
    CustomOp m_spec;
};

} // namespace

CustomOp flexErfOp()
{
    CustomOp op;
    op.name = "FlexErf";
    op.version = 1;
    op.transform = [](const float *in, float *out, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i)
            out[i] = static_cast<float>(std::erf(in[i]));
    };
    return op;
}

struct LiteRtRuntime::Impl
{
    // Reverse destruction order: buffers, compiled model, custom kernels, env.
    std::unique_ptr<litert::Environment> env;
    std::vector<std::unique_ptr<ElementwiseCustomOp>> customOps;
    std::unique_ptr<litert::CompiledModel> compiled;
    std::vector<litert::TensorBuffer> inputs;
    std::vector<litert::TensorBuffer> outputs;
    std::size_t inputElements = 0;
    std::size_t outputElements = 0;
    int outputIndex = 0;
};

LiteRtRuntime::LiteRtRuntime() : d(new Impl) {}
LiteRtRuntime::~LiteRtRuntime() = default;

bool LiteRtRuntime::initialize(const std::string &modelPath,
                               const std::vector<int> &inputShape,
                               std::string *error,
                               const Options &opts)
{
    d->compiled.reset();
    d->inputs.clear();
    d->outputs.clear();
    d->customOps.clear();
    d->env.reset();
    d->inputElements = 0;
    d->outputElements = 0;
    d->outputIndex = 0;

    if (modelPath.empty() || inputShape.empty()) {
        setError(error, "empty LiteRT model path or input shape");
        return false;
    }

    std::size_t expectedElements = 1;
    for (int dim : inputShape) {
        if (dim <= 0 || static_cast<std::size_t>(dim)
                            > std::numeric_limits<std::size_t>::max() / expectedElements) {
            setError(error, "invalid LiteRT input shape");
            return false;
        }
        expectedElements *= static_cast<std::size_t>(dim);
    }

    std::vector<litert::EnvironmentOptions::Option> envOptionStorage;
    litert::EnvironmentOptions envOptions(
            litert::Span<const litert::EnvironmentOptions::Option>(
                envOptionStorage.data(), envOptionStorage.size()));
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
    litert::Options litertOptions = std::move(*optionsResult);

    auto cpuResult = litertOptions.SetHardwareAccelerators(litert::HwAccelerators::kCpu);
    if (!cpuResult) {
        setError(error, "LiteRT CPU accelerator: " + cpuResult.Error().Message());
        return false;
    }

    const int threads = opts.threads < 1 ? 1 : (opts.threads > 4 ? 4 : opts.threads);
    auto cpuOptionsResult = litertOptions.GetCpuOptions();
    if (!cpuOptionsResult) {
        setError(error, "LiteRT CPU options: " + cpuOptionsResult.Error().Message());
        return false;
    }
    auto threadResult = cpuOptionsResult->SetNumThreads(threads);
    if (!threadResult) {
        setError(error, "LiteRT CPU thread count: " + threadResult.Error().Message());
        return false;
    }

    for (const CustomOp &spec : opts.customOps) {
        if (spec.name.empty()) {
            setError(error, "LiteRT custom op has empty name");
            return false;
        }
        std::unique_ptr<ElementwiseCustomOp> kernel(new ElementwiseCustomOp(spec));
        auto addResult = litertOptions.AddCustomOpKernel(*kernel);
        if (!addResult) {
            setError(error, "LiteRT custom op " + spec.name + ": "
                                + addResult.Error().Message());
            return false;
        }
        // The kernel must outlive the compiled model that references it.
        d->customOps.push_back(std::move(kernel));
    }

    auto modelResult = litert::CompiledModel::Create(
        *d->env, modelPath, litertOptions);
    if (!modelResult) {
        setError(error, "LiteRT model compile: " + modelResult.Error().Message());
        return false;
    }
    d->compiled.reset(new litert::CompiledModel(std::move(*modelResult)));

    auto resizeResult = d->compiled->ResizeInputTensor(
        0, 0, litert::Span<const int>(inputShape.data(), inputShape.size()));
    if (!resizeResult) {
        // Some exports serialize a fixed placeholder dimension rather than a
        // dynamic one; TFLite's non-strict resize handles those models.
        resizeResult = d->compiled->ResizeInputTensorNonStrict(
            0, 0, litert::Span<const int>(inputShape.data(), inputShape.size()));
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

    if (d->inputs.empty() || d->outputs.empty()) {
        setError(error, "LiteRT model has no input/output buffers");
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

    auto actualInputElements = inputType->Layout().NumElements();
    if (!actualInputElements || *actualInputElements != expectedElements) {
        setError(error, "LiteRT input size mismatch: expected "
                            + std::to_string(expectedElements) + ", got "
                            + std::to_string(actualInputElements ? *actualInputElements : 0));
        d->outputs.clear();
        d->inputs.clear();
        d->compiled.reset();
        return false;
    }

    int selected = opts.outputIndex;
    std::size_t selectedElements = 0;
    if (selected >= 0) {
        if (static_cast<std::size_t>(selected) >= d->outputs.size()) {
            setError(error, "LiteRT output index out of range");
            d->outputs.clear();
            d->inputs.clear();
            d->compiled.reset();
            return false;
        }
        auto type = d->outputs.at(static_cast<std::size_t>(selected)).TensorType();
        if (!type || type->ElementType() != litert::ElementType::Float32) {
            setError(error, "LiteRT selected output is not float32");
            d->outputs.clear();
            d->inputs.clear();
            d->compiled.reset();
            return false;
        }
        auto elements = type->Layout().NumElements();
        selectedElements = elements ? *elements : 0;
    } else {
        std::size_t best = 0;
        for (std::size_t i = 0; i < d->outputs.size(); ++i) {
            auto type = d->outputs[i].TensorType();
            if (!type || type->ElementType() != litert::ElementType::Float32) continue;
            auto elements = type->Layout().NumElements();
            if (elements && *elements > best) {
                best = *elements;
                selected = static_cast<int>(i);
            }
        }
        selectedElements = best;
    }

    if (selected < 0 || selectedElements == 0) {
        setError(error, "LiteRT model has no usable float32 output");
        d->outputs.clear();
        d->inputs.clear();
        d->compiled.reset();
        return false;
    }

    d->inputElements = expectedElements;
    d->outputElements = selectedElements;
    d->outputIndex = selected;
    return true;
}

bool LiteRtRuntime::ready() const
{
    return d->env && d->compiled && !d->inputs.empty() && !d->outputs.empty()
           && d->inputElements > 0 && d->outputElements > 0;
}

std::string LiteRtRuntime::runtimeVersion() const
{
    return std::string("LiteRT v2.3.2 (source build; Sailfish kit 1.0.0)");
}

std::size_t LiteRtRuntime::inputElements() const
{
    return d->inputElements;
}

std::size_t LiteRtRuntime::outputElements() const
{
    return d->outputElements;
}

int LiteRtRuntime::outputIndex() const
{
    return d->outputIndex;
}

std::vector<float> LiteRtRuntime::predict(const float *input,
                                          std::size_t count,
                                          std::string *error) const
{
    std::vector<float> result;
    if (!ready()) {
        setError(error, "LiteRT runtime is not initialised");
        return result;
    }
    if (!input || count != d->inputElements) {
        setError(error, "LiteRT input chunk is not "
                            + std::to_string(d->inputElements) + " values");
        return result;
    }

    auto write = d->inputs.at(0).Write(
        litert::Span<const float>(input, count));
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

    result.assign(d->outputElements, 0.0f);
    auto read = d->outputs.at(static_cast<std::size_t>(d->outputIndex)).Read(
        litert::Span<float>(result.data(), result.size()));
    if (!read) {
        setError(error, "LiteRT output read: " + read.Error().Message());
        result.clear();
        return result;
    }
    return result;
}

} // namespace litertkit

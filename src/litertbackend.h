#ifndef LITERTBACKEND_H
#define LITERTBACKEND_H

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

/*
 * Thin native BirdNET+ V3.0 inference wrapper around LiteRT's C++ API.
 *
 * The LiteRT headers are kept out of the application headers via the pimpl so
 * only this translation unit needs the LiteRT include path and C++20. The app
 * uses std::vector<float> at the boundary; QVector conversion stays in
 * BirdNetEngine.
 */
class BirdNetLiteRt
{
public:
    BirdNetLiteRt();
    ~BirdNetLiteRt();

    BirdNetLiteRt(const BirdNetLiteRt &) = delete;
    BirdNetLiteRt &operator=(const BirdNetLiteRt &) = delete;

    bool initialize(const std::string &modelPath,
                    std::size_t inputSamples,
                    std::string *error = nullptr,
                    int numThreads = 1);

    // Like initialize(), but also registers the small native FlexErf kernel
    // required by the official BirdNET Geomodel TFLite exports. The acoustic
    // model does not use this path.
    bool initializeWithFlexErf(const std::string &modelPath,
                               std::size_t inputSamples,
                               std::string *error = nullptr,
                               int numThreads = 1);

    // Returns one probability per classifier class, in Labels.csv row order.
    std::vector<float> predict(const float *samples,
                               std::size_t count,
                               std::string *error = nullptr) const;

    bool ready() const;
    std::size_t inputSamples() const;
    std::size_t outputClasses() const;
    std::string runtimeVersion() const;

private:
    bool initializeInternal(const std::string &modelPath,
                            std::size_t inputSamples,
                            std::string *error,
                            int numThreads,
                            bool withFlexErf);

    struct Impl;
    std::unique_ptr<Impl> d;
};

#endif // LITERTBACKEND_H

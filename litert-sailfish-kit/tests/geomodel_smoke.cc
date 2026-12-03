// Custom-op smoke for the reusable LiteRT kit.
// Usage: litert_kit_geomodel_smoke MODEL
#include "litert_runtime.h"

#include <cmath>
#include <cstddef>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::cerr << "usage: " << argv[0] << " GEOMODEL.tflite\n";
        return 2;
    }

    litertkit::LiteRtRuntime engine;
    litertkit::Options options;
    options.threads = 1;
    options.customOps.push_back(litertkit::flexErfOp());

    std::string error;
    if (!engine.initialize(argv[1], {1, 3}, &error, options)) {
        std::cerr << "geomodel init failed: " << error << "\n";
        return 1;
    }
    if (!engine.ready() || engine.inputElements() != 3 || engine.outputElements() != 14082) {
        std::cerr << "unexpected geomodel contract: input=" << engine.inputElements()
                  << " outputs=" << engine.outputElements() << "\n";
        return 1;
    }

    // Helsinki, week 47: latitude, longitude, week.
    const float location[3] = {60.1699f, 24.9384f, 47.0f};
    const std::vector<float> scores = engine.predict(location, 3, &error);
    if (!error.empty() || scores.size() != 14082) {
        std::cerr << "geomodel predict failed: " << error << "\n";
        return 1;
    }

    for (float score : scores) {
        if (!std::isfinite(score) || score < 0.0f || score > 1.0f) {
            std::cerr << "geomodel produced an invalid probability\n";
            return 1;
        }
    }

    std::cout << engine.runtimeVersion()
              << " input=" << engine.inputElements()
              << " outputs=" << engine.outputElements() << "\n";
    std::cout << "GEOMODEL CUSTOM-OP SMOKE: PASS\n";
    return 0;
}

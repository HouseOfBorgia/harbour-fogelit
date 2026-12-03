// Host-side proof for the reusable LiteRT kit.
// Usage: litert_kit_smoke MODEL.tflite LABELS.csv SOUND.wav
#include "litert_runtime.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

static bool readWav(const std::string &path, std::vector<float> *samples)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    char riff[12];
    in.read(riff, 12);
    if (std::memcmp(riff, "RIFF", 4) || std::memcmp(riff + 8, "WAVE", 4))
        return false;

    int channels = 0;
    int bits = 0;
    int rate = 0;
    while (in) {
        char id[4];
        uint32_t size = 0;
        in.read(id, 4);
        if (in.gcount() != 4) break;
        in.read(reinterpret_cast<char *>(&size), 4);
        if (in.gcount() != 4) break;
        if (!std::memcmp(id, "fmt ", 4)) {
            char fmt[16];
            in.read(fmt, 16);
            if (in.gcount() != 16) return false;
            uint16_t format = 0;
            std::memcpy(&format, fmt, 2);
            std::memcpy(&channels, fmt + 2, 2);
            std::memcpy(&rate, fmt + 4, 4);
            std::memcpy(&bits, fmt + 14, 2);
            if (format != 1 || channels != 1 || bits != 16 || rate != 32000)
                return false;
            if (size > 16) in.seekg(size - 16, std::ios::cur);
        } else if (!std::memcmp(id, "data", 4)) {
            std::vector<char> raw(size);
            in.read(raw.data(), raw.size());
            if (in.gcount() != static_cast<std::streamsize>(size)) return false;
            samples->reserve(size / 2);
            for (uint32_t i = 0; i + 1 < size; i += 2) {
                int16_t pcm = 0;
                std::memcpy(&pcm, raw.data() + i, 2);
                samples->push_back(static_cast<float>(pcm) / 32768.0f);
            }
            return true;
        } else {
            in.seekg(size, std::ios::cur);
        }
    }
    return false;
}

static std::vector<std::string> splitCsv(const std::string &line)
{
    std::vector<std::string> fields;
    std::string field;
    bool quoted = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '"') {
            if (quoted && i + 1 < line.size() && line[i + 1] == '"') {
                field.push_back('"');
                ++i;
            } else {
                quoted = !quoted;
            }
        } else if (c == ',' && !quoted) {
            fields.push_back(field);
            field.clear();
        } else if (c != '\r') {
            field.push_back(c);
        }
    }
    fields.push_back(field);
    return fields;
}

static std::vector<std::string> readLabels(const std::string &path)
{
    std::ifstream in(path);
    std::string line;
    if (!std::getline(in, line)) return {};
    const std::vector<std::string> header = splitCsv(line);
    std::size_t sciColumn = header.size();
    for (std::size_t i = 0; i < header.size(); ++i) {
        if (header[i] == "scientific_name") {
            sciColumn = i;
            break;
        }
    }
    if (sciColumn == header.size()) return {};

    std::vector<std::string> labels;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        const std::vector<std::string> fields = splitCsv(line);
        if (sciColumn < fields.size() && !fields[sciColumn].empty())
            labels.push_back(fields[sciColumn]);
    }
    return labels;
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        std::cerr << "usage: " << argv[0] << " MODEL LABELS WAV\n";
        return 2;
    }

    std::vector<float> wav;
    if (!readWav(argv[3], &wav) || wav.size() < 96000) {
        std::cerr << "failed to read 32 kHz mono PCM16 WAV with >=96000 samples\n";
        return 2;
    }
    const std::vector<std::string> labels = readLabels(argv[2]);
    std::cout << "labels=" << labels.size() << " wav_samples=" << wav.size() << "\n";

    litertkit::LiteRtRuntime engine;
    litertkit::Options options;
    options.threads = 1;
    std::string error;
    if (!engine.initialize(argv[1], {1, 96000}, &error, options)) {
        std::cerr << "init failed: " << error << "\n";
        return 1;
    }
    std::cout << engine.runtimeVersion()
              << " input=" << engine.inputElements()
              << " outputs=" << engine.outputElements() << "\n";

    const std::vector<float> scores = engine.predict(wav.data(), 96000, &error);
    if (!error.empty() || scores.size() != engine.outputElements()) {
        std::cerr << "predict failed: " << error << "\n";
        return 1;
    }

    std::vector<int> order(scores.size());
    std::iota(order.begin(), order.end(), 0);
    std::partial_sort(order.begin(), order.begin() + 10, order.end(),
                      [&](int a, int b) { return scores[a] > scores[b]; });
    for (int i = 0; i < 10; ++i) {
        const int idx = order[i];
        const std::string sci = static_cast<std::size_t>(idx) < labels.size()
                                    ? labels[static_cast<std::size_t>(idx)]
                                    : std::string("?");
        std::cout << idx << '\t' << sci << '\t' << scores[idx] << "\n";
    }
    return 0;
}

#include "inferenceworker.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QMap>
#include <QSettings>
#include <QString>
#include <QVector>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct Row {
    QString sci;
    QString common;
};

std::vector<Row> readAcousticLabels(const std::string &path)
{
    std::vector<Row> rows;
    std::ifstream in(path);
    std::string line;
    std::getline(in, line); // header
    while (std::getline(in, line)) {
        std::stringstream ss(line);
        std::string ix, id, sci;
        if (!std::getline(ss, ix, ',') || !std::getline(ss, id, ',')
                || !std::getline(ss, sci, ','))
            continue;
        rows.push_back({QString::fromStdString(sci), QString()});
    }
    return rows;
}

std::vector<Row> readGeoLabels(const std::string &path)
{
    std::vector<Row> rows;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos) continue;
        const std::size_t next = line.find('\t', tab + 1);
        const std::string sci = line.substr(tab + 1, next - tab - 1);
        const std::string common = next == std::string::npos
                                       ? std::string()
                                       : line.substr(next + 1);
        rows.push_back({QString::fromStdString(sci),
                        QString::fromStdString(common)});
    }
    return rows;
}

QString normalize(const QString &s)
{
    QString out;
    for (QChar c : s) {
        if (c.isLetterOrNumber()) out.append(c.toLower());
    }
    return out;
}

QVector<float> readFirstChunk(const std::string &path, int frames)
{
    QFile f(QString::fromStdString(path));
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray head = f.read(44);
    if (head.size() < 44 || !head.startsWith("RIFF") || !head.contains("WAVE"))
        return {};
    f.seek(44);
    QVector<float> out;
    out.reserve(frames);
    for (int i = 0; i < frames; ++i) {
        char raw[2];
        if (f.read(raw, 2) != 2) break;
        const auto v = static_cast<std::int16_t>(
            (static_cast<unsigned char>(raw[0]))
            | (static_cast<unsigned char>(raw[1]) << 8));
        out.append(float(v) / 32768.0f);
    }
    return out;
}

template <class T>
std::vector<int> topIndices(const std::vector<T> &values, int n)
{
    std::vector<int> idx(values.size());
    std::iota(idx.begin(), idx.end(), 0);
    std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) {
        return values[a] > values[b];
    });
    if (int(idx.size()) > n) idx.resize(n);
    return idx;
}

bool g_acousticDone = false;
bool g_geoInitDone = false;
bool g_geoScoresDone = false;
QVector<float> g_acousticScores;
QVector<float> g_geoScores;
int g_acousticClasses = 0;
int g_geoClasses = 0;

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.size() < 6) {
        std::cerr << "usage: " << args.at(0).toStdString()
                  << " acoustic.tflite geo.tflite labels.csv geo-labels.txt wav\n";
        return 2;
    }
    const std::string acousticModel = args.at(1).toStdString();
    const std::string geoModel = args.at(2).toStdString();
    const std::string acousticLabels = args.at(3).toStdString();
    const std::string geoLabelsPath = args.at(4).toStdString();
    const std::string wav = args.at(5).toStdString();

    QSettings().setValue(QStringLiteral("inferenceThreads"), 1);

    InferenceWorker worker;
    QObject::connect(&worker, &InferenceWorker::initialized,
                     [](bool ok, const QString &error, int, int classes,
                        const QString &, quint64) {
                         if (!ok) qWarning() << "acoustic init failed:" << error;
                         else g_acousticClasses = classes;
                     });
    QObject::connect(&worker, &InferenceWorker::scoresReady,
                     [](const QVector<float> &scores, quint64, quint64,
                        const QString &error) {
                         if (!error.isEmpty()) {
                             qWarning() << "acoustic predict failed:" << error;
                             return;
                         }
                         g_acousticScores = scores;
                         g_acousticDone = true;
                     });
    QObject::connect(&worker, &InferenceWorker::geoInitialized,
                     [](bool ok, const QString &error, int classes, quint64) {
                         if (!ok) qWarning() << "geo init failed:" << error;
                         else {
                             g_geoClasses = classes;
                             g_geoInitDone = true;
                         }
                     });
    QObject::connect(&worker, &InferenceWorker::geoScoresReady,
                     [](const QVector<float> &scores, quint64, quint64,
                        const QString &error) {
                         if (!error.isEmpty()) {
                             qWarning() << "geo predict failed:" << error;
                             return;
                         }
                         g_geoScores = scores;
                         g_geoScoresDone = true;
                     });

    const QVector<float> chunk = readFirstChunk(wav, 96000);
    if (chunk.size() != 96000) {
        qCritical() << "failed to read 96000 samples from" << wav.c_str();
        return 2;
    }

    worker.initialize(QString::fromStdString(acousticModel), 96000, 1);
    worker.predict(chunk, 1, 1);
    worker.initializeGeomodel(QString::fromStdString(geoModel), 1);
    worker.predictGeomodel(60.1699, 24.9384, 47.0, 1, 1);

    if (!g_acousticDone || g_acousticClasses != 11725
            || g_acousticScores.size() != 11725) {
        qCritical() << "acoustic smoke failed: classes" << g_acousticClasses
                    << "scores" << g_acousticScores.size();
        return 3;
    }
    if (!g_geoInitDone || g_geoClasses != 14082 || !g_geoScoresDone
            || g_geoScores.size() != 14082) {
        qCritical() << "geo smoke failed: classes" << g_geoClasses
                    << "scores" << g_geoScores.size();
        return 4;
    }

    const auto acousticRows = readAcousticLabels(acousticLabels);
    const auto geoRows = readGeoLabels(geoLabelsPath);
    if (int(acousticRows.size()) != g_acousticScores.size()
            || int(geoRows.size()) != g_geoScores.size()) {
        qCritical() << "label count mismatch";
        return 5;
    }

    QMap<QString, int> geoIndex;
    for (int i = 0; i < int(geoRows.size()); ++i)
        geoIndex[normalize(geoRows[size_t(i)].sci)] = i;

    std::cout << "\n=== WORKER SMOKE: BOTH MODELS ===\n"
              << "acoustic classes: " << g_acousticClasses
              << ", geo classes: " << g_geoClasses << "\n";

    std::cout << "\nTop acoustic candidates (Helsinki wk47 geo prior):\n";
    for (int i : topIndices(g_acousticScores.toStdVector(), 10)) {
        const auto &row = acousticRows[size_t(i)];
        const int gi = geoIndex.value(normalize(row.sci), -1);
        const float p = gi >= 0 ? g_geoScores.at(gi) : -1.0f;
        std::cout << "  " << std::fixed << std::setprecision(4)
                  << g_acousticScores.at(i) << "  geo="
                  << (gi >= 0 ? std::to_string(p) : std::string("unmapped"))
                  << "  " << row.sci.toStdString() << "\n";
    }

    std::cout << "\nTop Geomodel taxa:\n";
    for (int i : topIndices(g_geoScores.toStdVector(), 5)) {
        const auto &row = geoRows[size_t(i)];
        std::cout << "  " << std::fixed << std::setprecision(4)
                  << g_geoScores.at(i) << "  " << row.sci.toStdString()
                  << " | " << row.common.toStdString() << "\n";
    }

    int mapped = 0, unmapped = 0, strictReject = 0, balancedReject = 0;
    for (int i = 0; i < g_acousticScores.size(); ++i) {
        const float conf = g_acousticScores.at(i);
        if (conf < 0.05f) continue;
        const int gi = geoIndex.value(normalize(acousticRows[size_t(i)].sci), -1);
        if (gi < 0) {
            ++unmapped;
            continue;
        }
        ++mapped;
        const float p = g_geoScores.at(gi);
        if (p < 0.15f) ++strictReject;
        if (p < 0.03f && conf < 0.85f) ++balancedReject;
    }
    std::cout << "\nCandidates >=0.05 rejected: strict=" << strictReject
              << ", balanced=" << balancedReject << "\n";
    std::cout << "=== WORKER SMOKE: PASS ===\n";
    return 0;
}

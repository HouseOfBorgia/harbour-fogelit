#include <QtQuick>
#include <sailfishapp.h>
#include <QGuiApplication>
#include <QQuickView>
#include <QQmlContext>
#include <QQmlEngine>
#include <QSettings>

#include "audiocapture.h"
#include "birdnetengine.h"
#include "journalmodel.h"
#include "wikihelper.h"

int main(int argc, char *argv[])
{
    QGuiApplication *app = SailfishApp::application(argc, argv);
    app->setOrganizationName(QStringLiteral("harbour-fogelit"));
    app->setApplicationName(QStringLiteral("harbour-fogelit"));
    app->setApplicationVersion(QStringLiteral("0.5.2"));

    QQuickView *view = SailfishApp::createView();

    // Explicit non-interactive navigation probe used by the emulator test;
    // never set by the app or exposed in the UI.
    QSettings bootSettings;
    view->rootContext()->setContextProperty(QStringLiteral("SelftestOpenSettings"),
                                             bootSettings.value(QStringLiteral("selftest/openSettings"), false).toBool());

    AudioCapture *audio = new AudioCapture(app);
    BirdNetEngine *engine = new BirdNetEngine(app);
    JournalModel *journal = new JournalModel(app);
    WikiHelper *wiki = new WikiHelper(app);

    // Wire audio -> engine -> journal/wiki
    QObject::connect(audio, &AudioCapture::chunkReady,
                     engine, &BirdNetEngine::processChunk, Qt::QueuedConnection);
    QObject::connect(engine, &BirdNetEngine::detectionConfirmed,
                     journal, &JournalModel::addDetection);
    QObject::connect(engine, &BirdNetEngine::detectionConfirmed,
                     wiki, &WikiHelper::prefetch);
    // File analysis emits one chunk only after the previous one was handled.
    QObject::connect(engine, &BirdNetEngine::chunkProcessed,
                     audio, &AudioCapture::onChunkConsumed);
    // End of a paced WAV run: return the engine to the paused state so the UI
    // does not claim it is still analysing a finished file.
    QObject::connect(audio, &AudioCapture::fileAnalysisComplete,
                     engine, &BirdNetEngine::stop);
    QObject::connect(audio, &AudioCapture::captureFailed,
                     engine, &BirdNetEngine::onCaptureFailed);
    // Async image fetch finishes after the journal row exists —
    // fill the image in by species name (see setImagePathForSpecies).
    QObject::connect(wiki, &WikiHelper::imageReady,
                     journal, &JournalModel::setImagePathForSpecies);

    engine->setAudioCapture(audio);

    // "Only show birds" must apply to stored rows as well as new detections.
    journal->setOnlyBirds(engine->onlyBirds());
    QObject::connect(engine, &BirdNetEngine::onlyBirdsChanged,
                     journal, [engine, journal]() {
                         journal->setOnlyBirds(engine->onlyBirds());
                     });
    const auto syncBirdSpecies = [engine, journal]() {
        journal->setBirdSpecies(engine->birdSpecies());
    };
    QObject::connect(engine, &BirdNetEngine::taxonomyChanged,
                     journal, syncBirdSpecies);
    syncBirdSpecies();

    view->rootContext()->setContextProperty(QStringLiteral("AudioCapture"), audio);
    view->rootContext()->setContextProperty(QStringLiteral("BirdNet"), engine);
    view->rootContext()->setContextProperty(QStringLiteral("Journal"), journal);
    view->rootContext()->setContextProperty(QStringLiteral("Wiki"), wiki);

    view->setSource(SailfishApp::pathTo(QStringLiteral("qml/harbour-fogelit.qml")));
    view->show();

    // Optional non-interactive verification hook (used by the full-pipe
    // emulator/device test). The invoker sandbox strips environment variables,
    // so a QSettings value is the reliable transport:
    //   [selftest]
    //   wav=/path/to/file.wav
    //   mockBackend=true    (only for emulator plumbing tests)
    QSettings &selftestSettings = bootSettings;
    QString testWav = selftestSettings.value(QStringLiteral("selftest/wav")).toString();
    qInfo() << "[selftest] config" << selftestSettings.fileName()
            << "wav" << testWav
            << "mockBackend" << selftestSettings.value(QStringLiteral("selftest/mockBackend"), false).toBool();
    if (testWav.isEmpty())
        testWav = QString::fromUtf8(qgetenv("FOGELIT_TEST_WAV"));
    if (!testWav.isEmpty()) {
        engine->prepareFileAnalysis();
        const QString err = audio->feedFileBuffer(testWav);
        qInfo() << "[selftest] wav" << testWav
                << (err.isEmpty() ? QStringLiteral("accepted") : err);
    }

    return app->exec();
}

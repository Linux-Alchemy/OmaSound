#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "state_store.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class OmaSoundTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void startsNeutralAndBypassed() {
        Backend backend;
        QCOMPARE(backend.activeProfileIndex(), -1);
        QVERIFY(!backend.eqEnabled());
        QVERIFY(!backend.dirty());
        QCOMPARE(backend.gains().size(), 10);
        for (const QVariant &gain : backend.gains())
            QCOMPARE(gain.toDouble(), 0.0);
    }

    void profilesLeaveDeviceVolumeAndMuteAlone() {
        Backend backend;
        backend.selectDevice(1);
        backend.setVolume(42);
        backend.toggleMute();

        backend.requestSelectProfile(0);
        QCOMPARE(backend.activeProfileName(), QString("Music"));
        QVERIFY(backend.eqEnabled());
        QCOMPARE(backend.deviceIndex(), 1);
        QCOMPARE(backend.volume(), 42);
        QVERIFY(backend.muted());

        // Switching devices carries the active EQ over cleanly.
        backend.selectDevice(2);
        QCOMPARE(backend.activeProfileName(), QString("Music"));
        QVERIFY(backend.eqEnabled());
        QCOMPARE(backend.gains()[0].toDouble(), 2.5);
    }

    void dirtyTracksValueAndRevertKeepsManualDeviceChoices() {
        Backend backend;
        backend.requestSelectProfile(0);
        const double original = backend.gains()[0].toDouble();
        backend.setBandGain(0, 6.0);
        QVERIFY(backend.dirty());

        // Returning to baseline clears dirty.
        backend.setBandGain(0, original);
        QVERIFY(!backend.dirty());

        // Manual device/volume change during dirty edit must survive Revert.
        backend.setBandGain(0, 8.0);
        backend.selectDevice(2);
        backend.setVolume(85);
        backend.revertChanges();
        QVERIFY(!backend.dirty());
        QCOMPARE(backend.gains()[0].toDouble(), original);
        QCOMPARE(backend.deviceIndex(), 2);
        QCOMPARE(backend.volume(), 85);
    }

    void flatZeroesGainsWithoutTouchingEnabledOrVolume() {
        Backend backend;
        backend.requestSelectProfile(0);
        backend.setVolume(55);
        QVERIFY(backend.eqEnabled());
        backend.flattenEq();
        QVERIFY(backend.eqEnabled());
        QCOMPARE(backend.volume(), 55);
        QVERIFY(backend.dirty());
        for (const QVariant &gain : backend.gains())
            QCOMPARE(gain.toDouble(), 0.0);
    }

    void factoryProfilesRemainImmutableAndNamesValidate() {
        Backend backend;
        backend.requestSelectProfile(0);
        backend.setBandGain(0, 7.5);

        QSignalSpy dialogSpy(&backend, &Backend::openSaveDialog);
        backend.requestSave();
        QCOMPARE(dialogSpy.count(), 1);
        QCOMPARE(dialogSpy.first().at(0).toString(), QString("Music copy"));
        QCOMPARE(dialogSpy.first().at(1).toBool(), false);

        QVERIFY(!backend.saveProfileAs("   ", false));
        QVERIFY(!backend.saveError().isEmpty());
        QVERIFY(!backend.saveProfileAs("music", false));
        QVERIFY(!backend.saveProfileAs("Bad\nName", false));

        QVERIFY(backend.saveProfileAs("Late Night", false));
        QVERIFY(backend.saveError().isEmpty());
        QVERIFY(!backend.dirty());
        QCOMPARE(backend.activeProfileName(), QString("Late Night"));
        QVERIFY(!backend.activeProfileFactory());

        // Original factory Music profile is unchanged.
        backend.requestSelectProfile(0);
        QCOMPARE(backend.gains()[0].toDouble(), 2.5);
    }

    void dirtySwitchRequiresResolution() {
        Backend backend;
        backend.requestSelectProfile(0);
        backend.setBandGain(0, 9.0);
        backend.requestSelectProfile(1);
        QVERIFY(backend.hasPendingAction());
        QCOMPARE(backend.activeProfileIndex(), 0);

        backend.resolvePending("keep");
        QVERIFY(!backend.hasPendingAction());
        QCOMPARE(backend.activeProfileIndex(), 0);
        QCOMPARE(backend.gains()[0].toDouble(), 9.0);

        backend.requestSelectProfile(1);
        backend.resolvePending("discard");
        QVERIFY(!backend.hasPendingAction());
        QVERIFY(!backend.dirty());
        QCOMPARE(backend.activeProfileIndex(), 1);
        QCOMPARE(backend.activeProfileName(), QString("Movies"));
    }

    void spectrumIsSilentWhenIdleAndReactsToDemoSignal() {
        Backend backend;
        QVERIFY(!backend.signalActive());
        QCOMPARE(backend.spectrum().size(), Backend::kSpectrumBars);
        for (const QVariant &v : backend.spectrum())
            QCOMPARE(v.toDouble(), 0.0);

        backend.toggleSignal();
        QVERIFY(backend.signalActive());
        bool anyLit = false;
        for (const QVariant &v : backend.spectrum())
            if (v.toDouble() > 0.01)
                anyLit = true;
        QVERIFY(anyLit);

        backend.toggleSignal();
        QVERIFY(!backend.signalActive());
        for (const QVariant &v : backend.spectrum())
            QCOMPARE(v.toDouble(), 0.0);
    }

    void stateStoreResolvesXdgPathAndHandlesFirstRun() {
        const QByteArray previousXdg = qgetenv("XDG_STATE_HOME");
        QTemporaryDir xdgDir;
        qputenv("XDG_STATE_HOME", xdgDir.path().toUtf8());
        const QString resolved = StateStore::defaultPath();
        if (previousXdg.isNull())
            qunsetenv("XDG_STATE_HOME");
        else
            qputenv("XDG_STATE_HOME", previousXdg);
        QCOMPARE(resolved, xdgDir.filePath("omasound/state.json"));

        const QVector<StateStore::FactoryIdentity> factories = {
            {QStringLiteral("factory-music"), QStringLiteral("Music")},
            {QStringLiteral("factory-movies"), QStringLiteral("Movies")},
        };
        StateStore store(xdgDir.filePath("omasound/state.json"));
        const StateStore::LoadResult firstRun = store.load(factories);
        QCOMPARE(firstRun.status, StateStore::LoadStatus::Missing);
        QVERIFY(firstRun.error.isEmpty());
        QVERIFY(!QFileInfo::exists(store.filePath()));
        QVERIFY(!QFileInfo::exists(xdgDir.filePath("omasound")));
    }

    void stateStoreSavesAtomicallyAndRoundTripsWithoutDeviceFields() {
        QTemporaryDir dir;
        const QString path = dir.filePath("omasound/state.json");
        const QVector<StateStore::FactoryIdentity> factories = {
            {QStringLiteral("factory-music"), QStringLiteral("Music")},
            {QStringLiteral("factory-movies"), QStringLiteral("Movies")},
        };

        StateStore store(path);
        StateStore::StoredState input;
        input.nextCustomId = 2;
        input.customProfiles = {
            {QStringLiteral("custom-1"),
             QStringLiteral("Late Night"),
             true,
             {2.5, 1.5, 0.0, -0.5, 0.0, 0.5, 1.0, 1.5, 2.0, 1.0}},
        };
        input.activeProfileId = QStringLiteral("custom-1");
        input.eqEnabled = true;
        input.gains = input.customProfiles[0].gains;

        const StateStore::SaveResult saved = store.save(input, factories);
        QVERIFY2(saved.ok, qPrintable(saved.error));

        QFileInfo dirInfo(dir.filePath("omasound"));
        QVERIFY(dirInfo.isDir());
        QCOMPARE(dirInfo.permissions() & (QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup
                                          | QFile::ReadOther | QFile::WriteOther | QFile::ExeOther),
                 QFileDevice::Permissions());

        QFileInfo fileInfo(path);
        QVERIFY(fileInfo.exists());
        QCOMPARE(fileInfo.permissions() & (QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup
                                           | QFile::ReadOther | QFile::WriteOther | QFile::ExeOther),
                 QFileDevice::Permissions());

        // No temporary files left behind and no device/volume/mute keys serialized.
        const QStringList entries = QDir(dir.filePath("omasound")).entryList(QDir::Files | QDir::Hidden);
        QCOMPARE(entries, QStringList{QStringLiteral("state.json")});

        QFile rawFile(path);
        QVERIFY(rawFile.open(QIODevice::ReadOnly));
        const QByteArray raw = rawFile.readAll();
        QVERIFY(!raw.contains("\"device\""));
        QVERIFY(!raw.contains("\"volume\""));
        QVERIFY(!raw.contains("\"mute\""));

        const StateStore::LoadResult loaded = store.load(factories);
        QCOMPARE(loaded.status, StateStore::LoadStatus::Loaded);
        QCOMPARE(loaded.state.nextCustomId, 2);
        QCOMPARE(loaded.state.customProfiles.size(), 1);
        QCOMPARE(loaded.state.customProfiles[0].id, QStringLiteral("custom-1"));
        QCOMPARE(loaded.state.customProfiles[0].name, QStringLiteral("Late Night"));
        QCOMPARE(loaded.state.customProfiles[0].eqEnabled, true);
        QCOMPARE(loaded.state.customProfiles[0].gains, input.gains);
        QCOMPARE(loaded.state.activeProfileId, QStringLiteral("custom-1"));
        QCOMPARE(loaded.state.eqEnabled, true);
        QCOMPARE(loaded.state.gains, input.gains);
    }

    void stateStoreRefusesCorruptSchemaAndSymlinksWithoutResetting() {
        const QVector<StateStore::FactoryIdentity> factories = {
            {QStringLiteral("factory-music"), QStringLiteral("Music")},
        };

        auto expectRejected = [&](const QByteArray &payload) {
            QTemporaryDir dir;
            QVERIFY(QDir(dir.path()).mkpath("omasound"));
            const QString path = dir.filePath("omasound/state.json");
            QVERIFY(write(path, payload));
            StateStore store(path);
            const StateStore::LoadResult result = store.load(factories);
            QCOMPARE(result.status, StateStore::LoadStatus::Error);
            QVERIFY(!result.error.isEmpty());
            // File must remain untouched on disk.
            QFile check(path);
            QVERIFY(check.open(QIODevice::ReadOnly));
            QCOMPARE(check.readAll(), payload);
        };

        // Malformed JSON
        expectRejected("{not valid json");
        // Unsupported schema version
        expectRejected(R"({"schemaVersion":2,"bandSchema":"10-band-v1","nextCustomId":1,"customProfiles":[],"effective":{"activeProfileId":"","eqEnabled":false,"gains":[0,0,0,0,0,0,0,0,0,0]}})");
        // Forbidden device/volume field
        expectRejected(R"({"schemaVersion":1,"bandSchema":"10-band-v1","nextCustomId":1,"volume":50,"customProfiles":[],"effective":{"activeProfileId":"","eqEnabled":false,"gains":[0,0,0,0,0,0,0,0,0,0]}})");
        // Out-of-range gain
        expectRejected(R"({"schemaVersion":1,"bandSchema":"10-band-v1","nextCustomId":1,"customProfiles":[],"effective":{"activeProfileId":"","eqEnabled":false,"gains":[15,0,0,0,0,0,0,0,0,0]}})");
        // Dangling activeProfileId
        expectRejected(R"({"schemaVersion":1,"bandSchema":"10-band-v1","nextCustomId":1,"customProfiles":[],"effective":{"activeProfileId":"custom-99","eqEnabled":true,"gains":[0,0,0,0,0,0,0,0,0,0]}})");
        // Name collision with factory preset
        expectRejected(R"({"schemaVersion":1,"bandSchema":"10-band-v1","nextCustomId":2,"customProfiles":[{"id":"custom-1","name":"music","eqEnabled":true,"gains":[0,0,0,0,0,0,0,0,0,0]}],"effective":{"activeProfileId":"custom-1","eqEnabled":true,"gains":[0,0,0,0,0,0,0,0,0,0]}})");
        // Duplicate custom profile IDs
        expectRejected(R"({"schemaVersion":1,"bandSchema":"10-band-v1","nextCustomId":3,"customProfiles":[{"id":"custom-1","name":"One","eqEnabled":true,"gains":[0,0,0,0,0,0,0,0,0,0]},{"id":"custom-1","name":"Two","eqEnabled":true,"gains":[0,0,0,0,0,0,0,0,0,0]}],"effective":{"activeProfileId":"custom-1","eqEnabled":true,"gains":[0,0,0,0,0,0,0,0,0,0]}})");
        // Unknown keys inside effective and customProfiles[i]
        expectRejected(R"({"schemaVersion":1,"bandSchema":"10-band-v1","nextCustomId":1,"customProfiles":[],"effective":{"activeProfileId":"","eqEnabled":false,"gains":[0,0,0,0,0,0,0,0,0,0],"device":"Headphones"}})");
        expectRejected(R"({"schemaVersion":1,"bandSchema":"10-band-v1","nextCustomId":2,"customProfiles":[{"id":"custom-1","name":"One","eqEnabled":true,"gains":[0,0,0,0,0,0,0,0,0,0],"mute":true}],"effective":{"activeProfileId":"custom-1","eqEnabled":true,"gains":[0,0,0,0,0,0,0,0,0,0]}})");
        // Non-NFC name and control-character name in JSON
        expectRejected("{\"schemaVersion\":1,\"bandSchema\":\"10-band-v1\",\"nextCustomId\":2,\"customProfiles\":[{\"id\":\"custom-1\",\"name\":\"Cafe\xCC\x81\",\"eqEnabled\":true,\"gains\":[0,0,0,0,0,0,0,0,0,0]}],\"effective\":{\"activeProfileId\":\"custom-1\",\"eqEnabled\":true,\"gains\":[0,0,0,0,0,0,0,0,0,0]}}");
        expectRejected(R"({"schemaVersion":1,"bandSchema":"10-band-v1","nextCustomId":2,"customProfiles":[{"id":"custom-1","name":"Bad\nName","eqEnabled":true,"gains":[0,0,0,0,0,0,0,0,0,0]}],"effective":{"activeProfileId":"custom-1","eqEnabled":true,"gains":[0,0,0,0,0,0,0,0,0,0]}})");
        // nextCustomId overflow & ceiling enforcement
        expectRejected(R"({"schemaVersion":1,"bandSchema":"10-band-v1","nextCustomId":1000000001,"customProfiles":[],"effective":{"activeProfileId":"","eqEnabled":false,"gains":[0,0,0,0,0,0,0,0,0,0]}})");
        expectRejected(R"({"schemaVersion":1,"bandSchema":"10-band-v1","nextCustomId":1,"customProfiles":[{"id":"custom-2147483647","name":"Overflow","eqEnabled":true,"gains":[0,0,0,0,0,0,0,0,0,0]}],"effective":{"activeProfileId":"custom-2147483647","eqEnabled":true,"gains":[0,0,0,0,0,0,0,0,0,0]}})");
        expectRejected(R"({"schemaVersion":1,"bandSchema":"10-band-v1","nextCustomId":1,"customProfiles":[{"id":"custom-1000000000","name":"AtCeiling","eqEnabled":true,"gains":[0,0,0,0,0,0,0,0,0,0]}],"effective":{"activeProfileId":"custom-1000000000","eqEnabled":true,"gains":[0,0,0,0,0,0,0,0,0,0]}})");
        // > 256 custom profiles
        {
            QByteArray many = R"({"schemaVersion":1,"bandSchema":"10-band-v1","nextCustomId":300,"customProfiles":[)";
            for (int i = 1; i <= StateStore::kMaxCustomProfiles + 1; ++i) {
                if (i > 1)
                    many.append(',');
                many.append(QStringLiteral(R"({"id":"custom-%1","name":"P%1","eqEnabled":false,"gains":[0,0,0,0,0,0,0,0,0,0]})")
                                .arg(i)
                                .toUtf8());
            }
            many.append(R"(],"effective":{"activeProfileId":"","eqEnabled":false,"gains":[0,0,0,0,0,0,0,0,0,0]}})");
            expectRejected(many);
        }
        // Oversized document (> 1 MiB)
        expectRejected(QByteArray(StateStore::kMaxDocumentBytes + 16, ' '));

        // Write-side ceiling symmetry
        {
            QTemporaryDir ceilingDir;
            StateStore ceilingStore(ceilingDir.filePath("omasound/state.json"));
            StateStore::StoredState over;
            over.nextCustomId = StateStore::kMaxCustomId + 1;
            QVERIFY(!ceilingStore.save(over, factories).ok);
        }

        // Non-regular leaf file (directory at state.json)
        {
            QTemporaryDir leafDir;
            QVERIFY(QDir(leafDir.path()).mkpath("omasound/state.json"));
            StateStore dirLeafStore(leafDir.filePath("omasound/state.json"));
            QCOMPARE(dirLeafStore.load(factories).status, StateStore::LoadStatus::Error);
            StateStore::StoredState emptyState;
            QVERIFY(!dirLeafStore.save(emptyState, factories).ok);
        }

        // Symlink refusal on leaf state file
        QTemporaryDir symDir;
        QVERIFY(QDir(symDir.path()).mkpath("omasound"));
        const QString target = symDir.filePath("outside.json");
        QVERIFY(write(target, R"({"schemaVersion":1,"bandSchema":"10-band-v1","nextCustomId":1,"customProfiles":[],"effective":{"activeProfileId":"","eqEnabled":false,"gains":[0,0,0,0,0,0,0,0,0,0]}})"));
        const QString linkPath = symDir.filePath("omasound/state.json");
        QVERIFY(QFile::link(target, linkPath));
        StateStore symStore(linkPath);
        QCOMPARE(symStore.load(factories).status, StateStore::LoadStatus::Error);
        StateStore::StoredState emptyState;
        QVERIFY(!symStore.save(emptyState, factories).ok);

        // Symlink refusal on app-owned parent directory
        QTemporaryDir dirLinkTmp;
        QVERIFY(QDir(dirLinkTmp.path()).mkpath("real-dir"));
        const QString dirLink = dirLinkTmp.filePath("omasound");
        QVERIFY(QFile::link(dirLinkTmp.filePath("real-dir"), dirLink));
        StateStore dirSymStore(dirLink + "/state.json");
        QCOMPARE(dirSymStore.load(factories).status, StateStore::LoadStatus::Error);
        QVERIFY(!dirSymStore.save(emptyState, factories).ok);
    }

    void stateStorePreservesPriorDataWhenDirectoryIsUnwritable() {
        QTemporaryDir dir;
        const QString stateDir = dir.filePath("omasound");
        const QString path = stateDir + "/state.json";
        const QVector<StateStore::FactoryIdentity> factories = {
            {QStringLiteral("factory-music"), QStringLiteral("Music")},
        };

        StateStore store(path);
        StateStore::StoredState initial;
        initial.activeProfileId = QStringLiteral("factory-music");
        initial.eqEnabled = true;
        initial.gains = {1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
        QVERIFY(store.save(initial, factories).ok);

        QFile before(path);
        QVERIFY(before.open(QIODevice::ReadOnly));
        const QByteArray originalBytes = before.readAll();
        before.close();

        // Make parent directory read-only so QSaveFile cannot create its atomic temp file.
        QVERIFY(QFile::setPermissions(stateDir, QFile::ReadOwner | QFile::ExeOwner));
        StateStore::StoredState updated = initial;
        updated.gains[0] = 9.0;
        const StateStore::SaveResult failed = store.save(updated, factories);
        QVERIFY(QFile::setPermissions(stateDir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

        QVERIFY(!failed.ok);
        QVERIFY(!failed.error.isEmpty());

        QFile after(path);
        QVERIFY(after.open(QIODevice::ReadOnly));
        QCOMPARE(after.readAll(), originalBytes);
    }

    void backendPersistsCustomProfilesAndEffectiveEqAcrossRestart() {
        QTemporaryDir dir;
        const QString path = dir.filePath("omasound/state.json");

        {
            Backend first(path);
            QVERIFY(first.storageError().isEmpty());
            QVERIFY(!first.storageBlocked());
            QVERIFY(!QFileInfo::exists(path));

            // Device/volume/mute mutations must stay outside persistence.
            first.selectDevice(2);
            first.setVolume(25);
            first.toggleMute();

            first.requestSelectProfile(0); // Music
            first.setBandGain(0, 8.0);
            QVERIFY(first.saveProfileAs("Late Night", false));
            QCOMPARE(first.activeProfileName(), QString("Late Night"));

            // In-place custom profile update.
            first.setBandGain(1, -3.5);
            first.requestSave();
            QVERIFY(!first.dirty());
            QVERIFY(first.storageError().isEmpty());
        }

        // Fresh Backend simulates app restart.
        {
            Backend second(path);
            QVERIFY(second.storageError().isEmpty());
            QVERIFY(!second.storageBlocked());
            QVERIFY(!second.dirty());
            QCOMPARE(second.activeProfileName(), QString("Late Night"));
            QVERIFY(!second.activeProfileFactory());
            QVERIFY(second.eqEnabled());
            QCOMPARE(second.gains()[0].toDouble(), 8.0);
            QCOMPARE(second.gains()[1].toDouble(), -3.5);
            // Non-profile audio controls remain unpersisted defaults.
            QCOMPARE(second.deviceIndex(), 0);
            QCOMPARE(second.volume(), 68);
            QVERIFY(!second.muted());

            // Dirty switch with Save commits both the custom edit and the switch atomically.
            second.setBandGain(2, 4.5);
            second.requestSelectProfile(2); // Gaming
            QVERIFY(second.hasPendingAction());
            second.resolvePending("save");
            QVERIFY(!second.hasPendingAction());
            QVERIFY(!second.dirty());
            QCOMPARE(second.activeProfileName(), QString("Gaming"));
        }

        {
            Backend third(path);
            QCOMPARE(third.activeProfileName(), QString("Gaming"));
            QCOMPARE(third.profiles().size(), 5);
            third.requestSelectProfile(4); // Late Night
            QCOMPARE(third.activeProfileName(), QString("Late Night"));
            QCOMPARE(third.gains()[2].toDouble(), 4.5);
        }
    }

    void backendNeverPersistsAbandonedDrafts() {
        QTemporaryDir dir;
        const QString path = dir.filePath("omasound/state.json");

        {
            Backend first(path);
            first.requestSelectProfile(0); // Music (eqEnabled=true, band 0 = 2.5)
            first.setBandGain(0, 11.0);
            first.flattenEq();
            first.setEqEnabled(false);
            QVERIFY(first.dirty());
            // Destroy without saving (simulates abnormal exit / kill).
        }

        Backend restarted(path);
        QVERIFY(!restarted.dirty());
        QCOMPARE(restarted.activeProfileName(), QString("Music"));
        QVERIFY(restarted.eqEnabled());
        QCOMPARE(restarted.gains()[0].toDouble(), 2.5);
    }

    void backendBlocksCorruptStorageAndRecoversOnRetry() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("omasound"));
        const QString path = dir.filePath("omasound/state.json");
        const QByteArray corrupt = "{broken json";
        QVERIFY(write(path, corrupt));

        Backend backend(path);
        QVERIFY(backend.storageBlocked());
        QVERIFY(!backend.storageError().isEmpty());
        QCOMPARE(backend.activeProfileIndex(), -1);
        QVERIFY(!backend.eqEnabled());

        // Neither saving nor selecting a profile may overwrite the corrupt file.
        QVERIFY(!backend.saveProfileAs("Blocked", false));
        QVERIFY(!backend.saveError().isEmpty());
        backend.requestSelectProfile(0);
        QCOMPARE(backend.activeProfileIndex(), -1);

        QFile check(path);
        QVERIFY(check.open(QIODevice::ReadOnly));
        QCOMPARE(check.readAll(), corrupt);
        check.close();

        // Repair the file externally and click Retry -> recovers cleanly.
        const QByteArray repaired =
            R"({"schemaVersion":1,"bandSchema":"10-band-v1","nextCustomId":2,"customProfiles":[{"id":"custom-1","name":"Recovered","eqEnabled":true,"gains":[1,0,0,0,0,0,0,0,0,0]}],"effective":{"activeProfileId":"custom-1","eqEnabled":true,"gains":[1,0,0,0,0,0,0,0,0,0]}})";
        QVERIFY(write(path, repaired));

        backend.retryLoad();
        QVERIFY(!backend.storageBlocked());
        QVERIFY(backend.storageError().isEmpty());
        QCOMPARE(backend.activeProfileName(), QString("Recovered"));
        QCOMPARE(backend.gains()[0].toDouble(), 1.0);
    }

    void backendKeepsDraftAndPriorStateOnSaveFailure() {
        QTemporaryDir dir;
        const QString stateDir = dir.filePath("omasound");
        const QString path = stateDir + "/state.json";

        Backend backend(path);
        backend.requestSelectProfile(0);
        QVERIFY(backend.saveProfileAs("Late Night", false));
        backend.setBandGain(0, 10.0);
        QVERIFY(backend.dirty());

        // Lock directory read-only so QSaveFile fails before replacing state.json.
        QVERIFY(QFile::setPermissions(stateDir, QFile::ReadOwner | QFile::ExeOwner));

        QSignalSpy quitSpy(&backend, &Backend::quitApproved);
        backend.requestSave();
        QVERIFY(backend.dirty());
        QVERIFY(!backend.storageError().isEmpty());
        QVERIFY(!backend.storageBlocked());

        backend.requestQuit();
        QVERIFY(backend.hasPendingAction());
        backend.resolvePending("save");
        QCOMPARE(quitSpy.count(), 0);
        QVERIFY(backend.dirty());

        QVERIFY(QFile::setPermissions(stateDir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

        // Prior saved file was untouched while directory was read-only.
        {
            Backend check(path);
            QCOMPARE(check.activeProfileName(), QString("Late Night"));
            QCOMPARE(check.gains()[0].toDouble(), 2.5);
        }

        // Retrying Save once writable commits the preserved draft cleanly.
        backend.requestSave();
        QVERIFY(!backend.dirty());
        QVERIFY(backend.storageError().isEmpty());

        Backend checkAfter(path);
        QCOMPARE(checkAfter.gains()[0].toDouble(), 10.0);
    }

    void backendHandlesDirtyNeutralBlankAndFactoryPendingFlows() {
        QTemporaryDir dir;
        const QString path = dir.filePath("omasound/state.json");

        // Dirty neutral edits abandoned never create state.json.
        {
            Backend neutral(path);
            neutral.setEqEnabled(true);
            neutral.setBandGain(0, 5.0);
            QVERIFY(neutral.dirty());
            neutral.revertChanges();
            QVERIFY(!neutral.dirty());
            QVERIFY(!QFileInfo::exists(path));
        }

        // Blank new profile persists cleanly across restart.
        {
            Backend first(path);
            QVERIFY(first.saveProfileAs("Blank Slate", true));
            QCOMPARE(first.activeProfileName(), QString("Blank Slate"));
            QVERIFY(!first.eqEnabled());
            QCOMPARE(first.gains()[0].toDouble(), 0.0);
        }
        {
            Backend reloaded(path);
            QCOMPARE(reloaded.activeProfileName(), QString("Blank Slate"));
            QVERIFY(!reloaded.eqEnabled());
        }

        // Dirty factory preset: no-op re-selection and boundary arrows do not prompt.
        {
            Backend b(path);
            b.requestSelectProfile(0); // Music
            b.setBandGain(0, 6.0);
            QVERIFY(b.dirty());
            b.requestSelectProfile(0);
            QVERIFY(!b.hasPendingAction());
            b.requestPreviousProfile();
            QVERIFY(!b.hasPendingAction());

            // Factory pending SelectProfile + Save commits copy & target switch atomically.
            b.requestSelectProfile(1); // Movies
            QVERIFY(b.hasPendingAction());
            QSignalSpy dialogSpy(&b, &Backend::openSaveDialog);
            b.resolvePending("save");
            QCOMPARE(dialogSpy.count(), 1);
            QVERIFY(b.saveProfileAs("Music Tuned", false));
            QVERIFY(!b.hasPendingAction());
            QVERIFY(!b.dirty());
            QCOMPARE(b.activeProfileName(), QString("Movies"));
        }
        {
            Backend verify(path);
            QCOMPARE(verify.activeProfileName(), QString("Movies"));
            // Music Tuned exists in library with its saved band 0 gain.
            int tunedIdx = -1;
            const QVariantList list = verify.profiles();
            for (int i = 0; i < list.size(); ++i)
                if (list[i].toMap().value("name").toString() == QStringLiteral("Music Tuned"))
                    tunedIdx = i;
            QVERIFY(tunedIdx >= 0);
            verify.requestSelectProfile(tunedIdx);
            QCOMPARE(verify.gains()[0].toDouble(), 6.0);
        }

        // Factory pending Quit + Save persists copy and emits quitApproved.
        {
            Backend b(path);
            b.requestSelectProfile(0); // Music
            b.setBandGain(3, 4.0);
            b.requestQuit();
            QVERIFY(b.hasPendingAction());
            QSignalSpy quitSpy(&b, &Backend::quitApproved);
            b.resolvePending("save");
            QVERIFY(b.saveProfileAs("Quit Copy", false));
            QCOMPARE(quitSpy.count(), 1);
        }
        {
            Backend verify(path);
            QCOMPARE(verify.activeProfileName(), QString("Quit Copy"));
            QCOMPARE(verify.gains()[3].toDouble(), 4.0);
        }
    }

    void backendTransientStorageErrorDismissAndBlockedNoOp() {
        QTemporaryDir dir;
        const QString stateDir = dir.filePath("omasound");
        const QString path = stateDir + "/state.json";

        // Blocked storage: clearStorageError() must NOT clear error or unblock.
        QVERIFY(QDir(dir.path()).mkpath("omasound"));
        QVERIFY(write(path, "{bad"));
        {
            Backend blocked(path);
            QVERIFY(blocked.storageBlocked());
            QVERIFY(!blocked.storageError().isEmpty());
            blocked.clearStorageError();
            QVERIFY(blocked.storageBlocked());
            QVERIFY(!blocked.storageError().isEmpty());
        }

        // Transient write failure on healthy store: clearStorageError() dismisses banner.
        QVERIFY(QFile::remove(path));
        Backend healthy(path);
        healthy.requestSelectProfile(0);
        QVERIFY(healthy.storageError().isEmpty());
        QVERIFY(QFile::setPermissions(stateDir, QFile::ReadOwner | QFile::ExeOwner));
        healthy.requestSelectProfile(1);
        QVERIFY(!healthy.storageBlocked());
        QVERIFY(!healthy.storageError().isEmpty());
        healthy.clearStorageError();
        QVERIFY(healthy.storageError().isEmpty());
        QVERIFY(QFile::setPermissions(stateDir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void englishCatalogListsEveryString() {
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend;

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Space toggles EQ; M toggles Mute with contrast-safe accent foreground.
        QVERIFY(!backend.eqEnabled());
        QTest::keyClick(window, Qt::Key_Space);
        QVERIFY(backend.eqEnabled());
        QTest::keyClick(window, 'm');
        QVERIFY(backend.muted());
        auto *muteButton = item(window->contentItem(), "muteButton");
        QVERIFY(muteButton);
        QCOMPARE(muteButton->property("contentItem").value<QQuickItem *>()->property("color").value<QColor>(),
                 theme.accentForeground());

        // Escape reverts unsaved EQ changes; Down picks the first profile.
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!backend.dirty());
        QVERIFY(!backend.eqEnabled());
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(backend.activeProfileName(), QString("Music"));
        QVERIFY(backend.eqEnabled());

        // Help popup opens on ? and closes on Escape.
        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        // Healthy storage leaves the error banner hidden.
        auto *storageBanner = item(window->contentItem(), "storageBanner");
        QVERIFY(storageBanner);
        QVERIFY(!storageBanner->isVisible());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void windowShowsStorageBannerOnCorruptStateAndClearsOnRetry() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("omasound"));
        const QString path = dir.filePath("omasound/state.json");
        QVERIFY(write(path, "{corrupt"));

        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(path);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto *storageBanner = item(window->contentItem(), "storageBanner");
        auto *actionButton = item(window->contentItem(), "storageActionButton");
        QVERIFY(storageBanner);
        QVERIFY(actionButton);
        QVERIFY(storageBanner->isVisible());
        QCOMPARE(actionButton->property("text").toString(), QString("Retry"));

        QVERIFY(QFile::remove(path));
        backend.retryLoad();
        QTRY_VERIFY(!storageBanner->isVisible());

        // Transient write failure shows Dismiss button and hides on click/clear.
        backend.requestSelectProfile(0);
        QVERIFY(QFile::setPermissions(dir.filePath("omasound"), QFile::ReadOwner | QFile::ExeOwner));
        backend.requestSelectProfile(1);
        QTRY_VERIFY(storageBanner->isVisible());
        QCOMPARE(actionButton->property("text").toString(), QString("Dismiss"));
        backend.clearStorageError();
        QTRY_VERIFY(!storageBanner->isVisible());
        QVERIFY(QFile::setPermissions(dir.filePath("omasound"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

        // Keyboard Enter in saveDialog completes dirty factory NewProfile without closing the reopened dialog.
        backend.setBandGain(0, 7.0);
        backend.requestNewProfile();
        QVERIFY(backend.hasPendingAction());
        auto *saveDialog = window->findChild<QObject *>("saveDialog");
        auto *nameField = window->findChild<QObject *>("nameField");
        QVERIFY(saveDialog);
        QVERIFY(nameField);
        backend.resolvePending("save");
        QTRY_VERIFY(saveDialog->property("opened").toBool());
        nameField->setProperty("text", QString("Enter Copy"));
        QMetaObject::invokeMethod(nameField, "accepted");
        QTRY_VERIFY(saveDialog->property("opened").toBool());
        QCOMPARE(window->property("saveStartBlank").toBool(), true);
        QCOMPARE(backend.activeProfileName(), QString("Enter Copy"));

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(OmaSoundTests)
#include "omasound_tests.moc"

#pragma once

#include <QCoreApplication>
#include <QString>
#include <QVector>

// Narrow C++ persistence seam for OmaSound custom output profiles and committed
// effective EQ state. Uses QSaveFile with direct-write fallback disabled under
// $XDG_STATE_HOME/omasound/state.json. Never persists device, volume, mute, or
// transient drafts; corrupt or unreadable state fails visibly.
class StateStore {
    Q_DECLARE_TR_FUNCTIONS(StateStore)

public:
    static constexpr int kSchemaVersion = 1;
    static constexpr int kBandCount = 10;
    static constexpr int kMaxCustomProfiles = 256;
    static constexpr int kMaxCustomId = 1000000000;
    static constexpr qint64 kMaxDocumentBytes = 1024 * 1024;
    static constexpr double kMinGain = -12.0;
    static constexpr double kMaxGain = 12.0;

    struct FactoryIdentity {
        QString id;
        QString name;
    };

    struct StoredProfile {
        QString id;
        QString name;
        bool eqEnabled = false;
        QVector<double> gains;
    };

    struct StoredState {
        int nextCustomId = 1;
        QVector<StoredProfile> customProfiles;
        QString activeProfileId;
        bool eqEnabled = false;
        QVector<double> gains = QVector<double>(kBandCount, 0.0);
    };

    enum class LoadStatus { Missing, Loaded, Error };

    struct LoadResult {
        LoadStatus status = LoadStatus::Missing;
        StoredState state;
        QString error;
    };

    struct SaveResult {
        bool ok = false;
        QString error;
    };

    static QString defaultPath();
    static QString normalizeName(const QString &raw);
    static bool validateName(const QString &normalized, QString *error);

    explicit StateStore(QString filePath = defaultPath());

    QString filePath() const { return m_filePath; }

    LoadResult load(const QVector<FactoryIdentity> &factories) const;
    SaveResult save(const StoredState &state, const QVector<FactoryIdentity> &factories) const;

private:
    QString m_filePath;
};

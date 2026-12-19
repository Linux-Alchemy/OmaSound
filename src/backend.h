#pragma once

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVector>

#include "state_store.h"

// Output-only fixture backend for the Omarchy app UI spike.
// Keeps device/volume/mute strictly independent of EQ profiles, preserves
// ADR 0002's 10-band output schema (±12 dB, 0.5 dB steps), and tracks dirty
// state by value comparison against the committed baseline.
class Backend : public QObject {
    Q_OBJECT

    Q_PROPERTY(QStringList devices READ devices CONSTANT)
    Q_PROPERTY(int deviceIndex READ deviceIndex NOTIFY deviceChanged)
    Q_PROPERTY(int volume READ volume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted NOTIFY volumeChanged)

    Q_PROPERTY(QStringList frequencyLabels READ frequencyLabels CONSTANT)
    Q_PROPERTY(QVariantList frequenciesHz READ frequenciesHz CONSTANT)
    Q_PROPERTY(bool eqEnabled READ eqEnabled NOTIFY eqChanged)
    Q_PROPERTY(QVariantList gains READ gains NOTIFY eqChanged)

    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY profilesChanged)
    Q_PROPERTY(int activeProfileIndex READ activeProfileIndex NOTIFY profilesChanged)
    Q_PROPERTY(QString activeProfileName READ activeProfileName NOTIFY profilesChanged)
    Q_PROPERTY(bool activeProfileFactory READ activeProfileFactory NOTIFY profilesChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY eqChanged)
    Q_PROPERTY(QString saveError READ saveError NOTIFY saveErrorChanged)
    Q_PROPERTY(QString storageError READ storageError NOTIFY storageErrorChanged)
    Q_PROPERTY(bool storageBlocked READ storageBlocked NOTIFY storageErrorChanged)
    Q_PROPERTY(bool hasPendingAction READ hasPendingAction NOTIFY pendingChanged)

    Q_PROPERTY(bool signalActive READ signalActive NOTIFY signalChanged)
    Q_PROPERTY(QVariantList spectrum READ spectrum NOTIFY spectrumChanged)
    Q_PROPERTY(QVariantList spectrumPeaks READ spectrumPeaks NOTIFY spectrumChanged)

public:
    static constexpr int kBandCount = 10;
    static constexpr int kSpectrumBars = 30;
    static constexpr double kMinGain = -12.0;
    static constexpr double kMaxGain = 12.0;

    explicit Backend(const QString &stateFilePath = {}, QObject *parent = nullptr);

    QStringList devices() const { return m_devices; }
    int deviceIndex() const { return m_deviceIndex; }
    int volume() const { return m_volume; }
    bool muted() const { return m_muted; }

    QStringList frequencyLabels() const { return m_frequencyLabels; }
    QVariantList frequenciesHz() const { return m_frequenciesHz; }
    bool eqEnabled() const { return m_eqEnabled; }
    QVariantList gains() const;

    QVariantList profiles() const;
    int activeProfileIndex() const { return m_activeProfileIndex; }
    QString activeProfileName() const;
    bool activeProfileFactory() const;
    bool dirty() const;
    QString saveError() const { return m_saveError; }
    QString storageError() const { return m_storageError; }
    bool storageBlocked() const { return m_storageBlocked; }
    bool hasPendingAction() const { return m_pendingKind != PendingKind::None; }

    bool signalActive() const { return m_signalActive; }
    QVariantList spectrum() const;
    QVariantList spectrumPeaks() const;

    Q_INVOKABLE void selectDevice(int index);
    Q_INVOKABLE void setVolume(int value);
    Q_INVOKABLE void toggleMute();

    Q_INVOKABLE void setEqEnabled(bool enabled);
    Q_INVOKABLE void toggleEq();
    Q_INVOKABLE void setBandGain(int index, double gain);
    Q_INVOKABLE void flattenEq();

    Q_INVOKABLE void requestSelectProfile(int index);
    Q_INVOKABLE void requestNextProfile();
    Q_INVOKABLE void requestPreviousProfile();
    Q_INVOKABLE void requestNewProfile();
    Q_INVOKABLE void requestSave();
    Q_INVOKABLE void requestQuit();

    Q_INVOKABLE bool saveProfileAs(const QString &rawName, bool startBlank);
    Q_INVOKABLE void revertChanges();
    Q_INVOKABLE void resolvePending(const QString &choice);
    Q_INVOKABLE void clearSaveError();
    Q_INVOKABLE void clearStorageError();
    Q_INVOKABLE void retryLoad();
    Q_INVOKABLE void toggleSignal();
    Q_INVOKABLE void setSignalActive(bool active);

signals:
    void deviceChanged();
    void volumeChanged();
    void eqChanged();
    void profilesChanged();
    void saveErrorChanged();
    void storageErrorChanged();
    void pendingChanged();
    void signalChanged();
    void spectrumChanged();
    void openSaveDialog(const QString &suggestedName, bool startBlank);
    void quitApproved();

private:
    struct Profile {
        QString id;
        QString name;
        bool factory = false;
        bool eqEnabled = false;
        QVector<double> gains;
    };

    enum class PendingKind { None, SelectProfile, NewProfile, Quit };

    void resetToFactoryProfiles();
    void loadFromStore();
    QVector<StateStore::FactoryIdentity> factoryIdentities() const;
    StateStore::StoredState buildSnapshot(const QVector<Profile> &profiles,
                                          int nextCustomId,
                                          int activeIndex,
                                          bool eqEnabled,
                                          const QVector<double> &gains) const;
    bool persistSnapshot(const StateStore::StoredState &snapshot, QString *errorOut);
    void setStorageState(bool blocked, const QString &error);
    void finishCommittedTransition(QVector<Profile> profiles,
                                   int nextCustomId,
                                   int effectiveIndex,
                                   bool completePending);
    void applyProfileAt(int index);
    void commitBaseline();
    void executePending();
    void clearPending();
    void setSaveError(const QString &error);
    void stepSpectrum();
    QString normalizeName(const QString &raw) const;
    bool validateName(const QString &normalized, const QString &ignoreId, QString *error) const;
    QString suggestCopyName(const QString &baseName) const;

    QStringList m_devices;
    int m_deviceIndex = 0;
    int m_volume = 68;
    bool m_muted = false;

    QStringList m_frequencyLabels;
    QVariantList m_frequenciesHz;
    bool m_eqEnabled = false;
    QVector<double> m_gains;

    bool m_baselineEnabled = false;
    QVector<double> m_baselineGains;

    QVector<Profile> m_profiles;
    int m_activeProfileIndex = -1;
    int m_nextCustomId = 1;

    StateStore m_stateStore;
    QString m_saveError;
    QString m_storageError;
    bool m_storageBlocked = false;
    PendingKind m_pendingKind = PendingKind::None;
    int m_pendingProfileIndex = -1;
    bool m_saveDialogCompletesPending = false;

    bool m_signalActive = false;
    QTimer m_spectrumTimer;
    double m_signalPhase = 0.0;
    QVector<double> m_spectrum;
    QVector<double> m_spectrumPeaks;
    QVector<int> m_peakHoldTicks;
};

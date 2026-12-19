#include "backend.h"

#include <QVariantMap>
#include <algorithm>
#include <cmath>

static_assert(Backend::kBandCount == StateStore::kBandCount, "Band counts must match StateStore");
static_assert(Backend::kMinGain == StateStore::kMinGain, "Min gain must match StateStore");
static_assert(Backend::kMaxGain == StateStore::kMaxGain, "Max gain must match StateStore");

namespace {

bool gainsEqual(const QVector<double> &a, const QVector<double> &b) {
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i)
        if (std::abs(a[i] - b[i]) > 1e-6)
            return false;
    return true;
}

double clampGain(double gain) {
    if (!std::isfinite(gain))
        return 0.0;
    return std::clamp(gain, Backend::kMinGain, Backend::kMaxGain);
}

} // namespace

Backend::Backend(const QString &stateFilePath, QObject *parent)
    : QObject(parent),
      m_devices{
          QStringLiteral("Desktop Headphones"),
          QStringLiteral("Studio Monitors"),
          QStringLiteral("HDMI Display Audio"),
      },
      m_frequencyLabels{
          QStringLiteral("31"),  QStringLiteral("63"),  QStringLiteral("125"), QStringLiteral("250"),
          QStringLiteral("500"), QStringLiteral("1k"),  QStringLiteral("2k"),  QStringLiteral("4k"),
          QStringLiteral("8k"),  QStringLiteral("16k"),
      },
      m_frequenciesHz{31.25, 62.5, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0},
      m_gains(kBandCount, 0.0),
      m_baselineGains(kBandCount, 0.0),
      m_stateStore(stateFilePath),
      m_spectrum(kSpectrumBars, 0.0),
      m_spectrumPeaks(kSpectrumBars, 0.0),
      m_peakHoldTicks(kSpectrumBars, 0) {
    m_spectrumTimer.setInterval(33);
    connect(&m_spectrumTimer, &QTimer::timeout, this, &Backend::stepSpectrum);
    loadFromStore();
}

QVariantList Backend::gains() const {
    QVariantList list;
    list.reserve(m_gains.size());
    for (double value : m_gains)
        list.append(value);
    return list;
}

QVariantList Backend::profiles() const {
    QVariantList list;
    list.reserve(m_profiles.size());
    for (const Profile &profile : m_profiles) {
        QVariantMap row;
        row.insert(QStringLiteral("id"), profile.id);
        row.insert(QStringLiteral("name"), profile.name);
        row.insert(QStringLiteral("factory"), profile.factory);
        list.append(row);
    }
    return list;
}

QString Backend::activeProfileName() const {
    if (m_activeProfileIndex >= 0 && m_activeProfileIndex < m_profiles.size())
        return m_profiles[m_activeProfileIndex].name;
    return {};
}

bool Backend::activeProfileFactory() const {
    if (m_activeProfileIndex >= 0 && m_activeProfileIndex < m_profiles.size())
        return m_profiles[m_activeProfileIndex].factory;
    return false;
}

bool Backend::dirty() const {
    return m_eqEnabled != m_baselineEnabled || !gainsEqual(m_gains, m_baselineGains);
}

void Backend::selectDevice(int index) {
    if (index < 0 || index >= m_devices.size() || index == m_deviceIndex)
        return;
    m_deviceIndex = index;
    emit deviceChanged();
}

void Backend::setVolume(int value) {
    const int clamped = std::clamp(value, 0, 100);
    if (clamped == m_volume)
        return;
    m_volume = clamped;
    emit volumeChanged();
}

void Backend::toggleMute() {
    m_muted = !m_muted;
    emit volumeChanged();
}

void Backend::setEqEnabled(bool enabled) {
    if (enabled == m_eqEnabled)
        return;
    m_eqEnabled = enabled;
    emit eqChanged();
}

void Backend::toggleEq() {
    setEqEnabled(!m_eqEnabled);
}

void Backend::setBandGain(int index, double gain) {
    if (index < 0 || index >= kBandCount)
        return;
    const double clamped = clampGain(gain);
    if (std::abs(m_gains[index] - clamped) <= 1e-6)
        return;
    m_gains[index] = clamped;
    emit eqChanged();
}

void Backend::flattenEq() {
    const QVector<double> flat(kBandCount, 0.0);
    if (gainsEqual(m_gains, flat))
        return;
    m_gains = flat;
    emit eqChanged();
}

void Backend::requestSelectProfile(int index) {
    if (index < 0 || index >= m_profiles.size())
        return;
    if (index == m_activeProfileIndex)
        return;
    if (dirty()) {
        m_pendingKind = PendingKind::SelectProfile;
        m_pendingProfileIndex = index;
        emit pendingChanged();
        return;
    }
    applyProfileAt(index);
}

void Backend::requestNextProfile() {
    if (m_profiles.isEmpty())
        return;
    const int next = m_activeProfileIndex < 0 ? 0 : std::min(m_activeProfileIndex + 1, int(m_profiles.size()) - 1);
    requestSelectProfile(next);
}

void Backend::requestPreviousProfile() {
    if (m_profiles.isEmpty())
        return;
    const int previous = m_activeProfileIndex <= 0 ? 0 : m_activeProfileIndex - 1;
    requestSelectProfile(previous);
}

void Backend::requestNewProfile() {
    if (dirty()) {
        m_pendingKind = PendingKind::NewProfile;
        m_pendingProfileIndex = -1;
        emit pendingChanged();
        return;
    }
    clearSaveError();
    m_saveDialogCompletesPending = false;
    emit openSaveDialog(QString(), true);
}

void Backend::requestSave() {
    if (!dirty())
        return;
    // Custom profiles update in place; immutable factory presets and neutral
    // edits ask for a name to save as a custom profile.
    if (m_activeProfileIndex >= 0 && !m_profiles[m_activeProfileIndex].factory) {
        QVector<Profile> candidate = m_profiles;
        candidate[m_activeProfileIndex].eqEnabled = m_eqEnabled;
        candidate[m_activeProfileIndex].gains = m_gains;
        const StateStore::StoredState snapshot =
            buildSnapshot(candidate, m_nextCustomId, m_activeProfileIndex, m_eqEnabled, m_gains);
        QString persistError;
        if (!persistSnapshot(snapshot, &persistError))
            return;
        m_profiles = std::move(candidate);
        commitBaseline();
        emit profilesChanged();
        return;
    }
    clearSaveError();
    m_saveDialogCompletesPending = false;
    const QString suggested = m_activeProfileIndex >= 0 ? suggestCopyName(m_profiles[m_activeProfileIndex].name)
                                                        : QString();
    emit openSaveDialog(suggested, false);
}

void Backend::requestQuit() {
    if (dirty()) {
        m_pendingKind = PendingKind::Quit;
        m_pendingProfileIndex = -1;
        emit pendingChanged();
        return;
    }
    emit quitApproved();
}

bool Backend::saveProfileAs(const QString &rawName, bool startBlank) {
    const QString normalized = normalizeName(rawName);
    QString error;
    if (!validateName(normalized, QString(), &error)) {
        setSaveError(error);
        return false;
    }
    if (m_nextCustomId >= StateStore::kMaxCustomId) {
        const QString limitError = tr("Could not save state to disk.");
        setStorageState(false, limitError);
        setSaveError(limitError);
        return false;
    }

    Profile created;
    created.id = QStringLiteral("custom-%1").arg(m_nextCustomId);
    created.name = normalized;
    created.factory = false;
    if (startBlank) {
        created.eqEnabled = false;
        created.gains = QVector<double>(kBandCount, 0.0);
    } else {
        created.eqEnabled = m_eqEnabled;
        created.gains = m_gains;
    }

    QVector<Profile> candidate = m_profiles;
    candidate.append(created);
    const int createdIndex = int(candidate.size()) - 1;
    const int candidateNextId = m_nextCustomId + 1;

    const bool switchAfterSave = m_saveDialogCompletesPending && m_pendingKind == PendingKind::SelectProfile
                              && m_pendingProfileIndex >= 0 && m_pendingProfileIndex < candidate.size();
    const int effectiveIndex = switchAfterSave ? m_pendingProfileIndex : createdIndex;
    const StateStore::StoredState snapshot = buildSnapshot(candidate,
                                                           candidateNextId,
                                                           effectiveIndex,
                                                           candidate[effectiveIndex].eqEnabled,
                                                           candidate[effectiveIndex].gains);
    QString persistError;
    if (!persistSnapshot(snapshot, &persistError)) {
        setSaveError(persistError);
        return false;
    }

    clearSaveError();
    finishCommittedTransition(std::move(candidate), candidateNextId, effectiveIndex, m_saveDialogCompletesPending);
    return true;
}

void Backend::revertChanges() {
    if (!dirty())
        return;
    // Restore pre-edit EQ only; never roll back manual device, volume, or mute.
    m_eqEnabled = m_baselineEnabled;
    m_gains = m_baselineGains;
    emit eqChanged();
}

void Backend::resolvePending(const QString &choice) {
    if (m_pendingKind == PendingKind::None)
        return;

    if (choice == QLatin1String("keep")) {
        clearPending();
        return;
    }

    if (choice == QLatin1String("discard")) {
        revertChanges();
        executePending();
        return;
    }

    if (choice == QLatin1String("save")) {
        if (m_activeProfileIndex >= 0 && !m_profiles[m_activeProfileIndex].factory) {
            QVector<Profile> candidate = m_profiles;
            candidate[m_activeProfileIndex].eqEnabled = m_eqEnabled;
            candidate[m_activeProfileIndex].gains = m_gains;

            const bool switchAfterSave = m_pendingKind == PendingKind::SelectProfile
                                      && m_pendingProfileIndex >= 0 && m_pendingProfileIndex < candidate.size();
            const int effectiveIndex = switchAfterSave ? m_pendingProfileIndex : m_activeProfileIndex;
            const StateStore::StoredState snapshot = buildSnapshot(candidate,
                                                                   m_nextCustomId,
                                                                   effectiveIndex,
                                                                   candidate[effectiveIndex].eqEnabled,
                                                                   candidate[effectiveIndex].gains);
            QString persistError;
            if (!persistSnapshot(snapshot, &persistError)) {
                clearPending();
                return;
            }

            finishCommittedTransition(std::move(candidate), m_nextCustomId, effectiveIndex, true);
            return;
        }
        // Factory or unnamed curve needs a custom name before continuing.
        clearSaveError();
        m_saveDialogCompletesPending = true;
        const QString suggested = m_activeProfileIndex >= 0 ? suggestCopyName(m_profiles[m_activeProfileIndex].name)
                                                            : QString();
        emit openSaveDialog(suggested, false);
    }
}

void Backend::clearSaveError() {
    setSaveError(QString());
}

void Backend::clearStorageError() {
    if (m_storageBlocked)
        return;
    setStorageState(false, QString());
}

void Backend::retryLoad() {
    clearPending();
    clearSaveError();
    loadFromStore();
}

QVariantList Backend::spectrum() const {
    QVariantList list;
    list.reserve(m_spectrum.size());
    for (double value : m_spectrum)
        list.append(value);
    return list;
}

QVariantList Backend::spectrumPeaks() const {
    QVariantList list;
    list.reserve(m_spectrumPeaks.size());
    for (double value : m_spectrumPeaks)
        list.append(value);
    return list;
}

void Backend::toggleSignal() {
    setSignalActive(!m_signalActive);
}

void Backend::setSignalActive(bool active) {
    if (active == m_signalActive)
        return;
    m_signalActive = active;
    emit signalChanged();
    if (m_signalActive) {
        stepSpectrum();
        m_spectrumTimer.start();
    } else {
        // Keep the timer stopped when idle; clear bars cleanly to silent floor.
        m_spectrumTimer.stop();
        m_spectrum.fill(0.0);
        m_spectrumPeaks.fill(0.0);
        m_peakHoldTicks.fill(0);
        emit spectrumChanged();
    }
}

void Backend::stepSpectrum() {
    // Synthetic multi-band playback signal for visual evaluation; reacts to
    // the active 10-band EQ curve, EQ bypass, volume, and mute.
    m_signalPhase += 0.14;
    const double volumeScale = m_muted ? 0.0 : (m_volume / 100.0);
    const double beat = 0.55 + 0.45 * std::pow(0.5 + 0.5 * std::sin(m_signalPhase * 1.45), 3.0);

    for (int i = 0; i < kSpectrumBars; ++i) {
        const double pos = double(i) / double(kSpectrumBars - 1);
        const double bass = std::exp(-pos * 4.5) * beat * 0.78;
        const double mids = std::exp(-std::pow((pos - 0.42) * 3.8, 2.0))
                          * (0.46 + 0.28 * std::sin(m_signalPhase * 0.85 + i * 0.55));
        const double treble = std::exp(-std::pow((pos - 0.84) * 4.2, 2.0))
                            * (0.32 + 0.28 * std::pow(0.5 + 0.5 * std::sin(m_signalPhase * 2.3 + i * 1.1), 2.0));
        const double shimmer = 0.08 * (0.5 + 0.5 * std::sin(m_signalPhase * 3.1 + i * 1.9));

        double raw = (bass + mids + treble + shimmer) * volumeScale;

        // Smoothly interpolate the active 10-band EQ curve across the 30 bars.
        if (m_eqEnabled && volumeScale > 0.0) {
            const double bandPos = pos * double(kBandCount - 1);
            const int b0 = std::clamp(int(std::floor(bandPos)), 0, kBandCount - 1);
            const int b1 = std::clamp(b0 + 1, 0, kBandCount - 1);
            const double frac = bandPos - double(b0);
            const double gainDb = m_gains[b0] * (1.0 - frac) + m_gains[b1] * frac;
            raw *= std::pow(10.0, gainDb / 28.0);
        }

        const double target = std::clamp(raw, 0.0, 1.0);
        // Fast attack, smooth analog decay.
        const double current = m_spectrum[i];
        m_spectrum[i] = target >= current ? (current + (target - current) * 0.65)
                                          : std::max(0.0, current - 0.055);

        // Classic 80s hi-fi peak-hold cap with brief hang then gravity fall.
        if (m_spectrum[i] >= m_spectrumPeaks[i]) {
            m_spectrumPeaks[i] = m_spectrum[i];
            m_peakHoldTicks[i] = 10;
        } else if (m_peakHoldTicks[i] > 0) {
            --m_peakHoldTicks[i];
        } else {
            m_spectrumPeaks[i] = std::max(m_spectrum[i], m_spectrumPeaks[i] - 0.032);
        }
    }
    emit spectrumChanged();
}

void Backend::resetToFactoryProfiles() {
    // Factory presets are synthetic fixture curves until Phase 6 listening acceptance.
    m_profiles = {
        {QStringLiteral("factory-music"),
         QStringLiteral("Music"),
         true,
         true,
         {2.5, 2.0, 1.0, 0.0, -0.5, 0.0, 1.0, 2.0, 2.5, 2.0}},
        {QStringLiteral("factory-movies"),
         QStringLiteral("Movies"),
         true,
         true,
         {3.5, 2.5, 1.0, 0.5, 1.5, 2.0, 1.5, 1.0, 0.5, 0.0}},
        {QStringLiteral("factory-gaming"),
         QStringLiteral("Gaming"),
         true,
         true,
         {-1.0, 0.0, 0.5, 1.0, 1.5, 2.0, 3.0, 2.5, 1.5, 0.5}},
        {QStringLiteral("factory-podcast"),
         QStringLiteral("Podcast"),
         true,
         true,
         {-4.0, -2.5, -1.0, 1.0, 2.5, 3.0, 2.0, 0.5, -1.0, -2.0}},
    };
}

void Backend::loadFromStore() {
    resetToFactoryProfiles();
    m_nextCustomId = 1;
    m_activeProfileIndex = -1;
    m_eqEnabled = false;
    m_gains = QVector<double>(kBandCount, 0.0);

    const StateStore::LoadResult result = m_stateStore.load(factoryIdentities());
    if (result.status == StateStore::LoadStatus::Missing) {
        setStorageState(false, QString());
        commitBaseline();
        emit profilesChanged();
        return;
    }
    if (result.status == StateStore::LoadStatus::Error) {
        setStorageState(true, result.error);
        commitBaseline();
        emit profilesChanged();
        return;
    }

    m_nextCustomId = result.state.nextCustomId;
    for (const auto &stored : result.state.customProfiles) {
        m_profiles.append({stored.id, stored.name, false, stored.eqEnabled, stored.gains});
    }
    if (!result.state.activeProfileId.isEmpty()) {
        for (int i = 0; i < m_profiles.size(); ++i) {
            if (m_profiles[i].id == result.state.activeProfileId) {
                m_activeProfileIndex = i;
                break;
            }
        }
    }
    m_eqEnabled = result.state.eqEnabled;
    m_gains = result.state.gains;
    setStorageState(false, QString());
    commitBaseline();
    emit profilesChanged();
}

QVector<StateStore::FactoryIdentity> Backend::factoryIdentities() const {
    QVector<StateStore::FactoryIdentity> result;
    for (const Profile &profile : m_profiles) {
        if (profile.factory)
            result.append({profile.id, profile.name});
    }
    return result;
}

StateStore::StoredState Backend::buildSnapshot(const QVector<Profile> &profiles,
                                               int nextCustomId,
                                               int activeIndex,
                                               bool eqEnabled,
                                               const QVector<double> &gains) const {
    StateStore::StoredState state;
    state.nextCustomId = nextCustomId;
    for (const Profile &profile : profiles) {
        if (!profile.factory)
            state.customProfiles.append({profile.id, profile.name, profile.eqEnabled, profile.gains});
    }
    if (activeIndex >= 0 && activeIndex < profiles.size())
        state.activeProfileId = profiles[activeIndex].id;
    state.eqEnabled = eqEnabled;
    state.gains = gains;
    return state;
}

bool Backend::persistSnapshot(const StateStore::StoredState &snapshot, QString *errorOut) {
    if (m_storageBlocked) {
        if (errorOut)
            *errorOut = m_storageError;
        return false;
    }
    const StateStore::SaveResult saved = m_stateStore.save(snapshot, factoryIdentities());
    if (!saved.ok) {
        setStorageState(false, saved.error);
        if (errorOut)
            *errorOut = saved.error;
        return false;
    }
    setStorageState(false, QString());
    return true;
}

void Backend::finishCommittedTransition(QVector<Profile> profiles,
                                        int nextCustomId,
                                        int effectiveIndex,
                                        bool completePending) {
    m_profiles = std::move(profiles);
    m_nextCustomId = nextCustomId;
    const PendingKind kind = completePending ? m_pendingKind : PendingKind::None;
    if (completePending)
        clearPending();

    m_activeProfileIndex = effectiveIndex;
    m_eqEnabled = m_profiles[effectiveIndex].eqEnabled;
    m_gains = m_profiles[effectiveIndex].gains;
    commitBaseline();
    emit profilesChanged();

    if (kind == PendingKind::NewProfile) {
        clearSaveError();
        emit openSaveDialog(QString(), true);
    } else if (kind == PendingKind::Quit) {
        emit quitApproved();
    }
}

void Backend::setStorageState(bool blocked, const QString &error) {
    if (m_storageBlocked == blocked && m_storageError == error)
        return;
    m_storageBlocked = blocked;
    m_storageError = error;
    emit storageErrorChanged();
}

void Backend::applyProfileAt(int index) {
    if (index == m_activeProfileIndex && !dirty())
        return;
    const Profile &profile = m_profiles[index];
    const StateStore::StoredState snapshot =
        buildSnapshot(m_profiles, m_nextCustomId, index, profile.eqEnabled, profile.gains);
    QString persistError;
    if (!persistSnapshot(snapshot, &persistError))
        return;

    m_activeProfileIndex = index;
    m_eqEnabled = profile.eqEnabled;
    m_gains = profile.gains;
    commitBaseline();
    emit profilesChanged();
}

void Backend::commitBaseline() {
    m_baselineEnabled = m_eqEnabled;
    m_baselineGains = m_gains;
    emit eqChanged();
}

void Backend::executePending() {
    const PendingKind kind = m_pendingKind;
    const int targetIndex = m_pendingProfileIndex;
    clearPending();

    if (kind == PendingKind::SelectProfile && targetIndex >= 0 && targetIndex < m_profiles.size()) {
        applyProfileAt(targetIndex);
    } else if (kind == PendingKind::NewProfile) {
        clearSaveError();
        emit openSaveDialog(QString(), true);
    } else if (kind == PendingKind::Quit) {
        emit quitApproved();
    }
}

void Backend::clearPending() {
    if (m_pendingKind == PendingKind::None && m_pendingProfileIndex == -1)
        return;
    m_pendingKind = PendingKind::None;
    m_pendingProfileIndex = -1;
    m_saveDialogCompletesPending = false;
    emit pendingChanged();
}

void Backend::setSaveError(const QString &error) {
    if (m_saveError == error)
        return;
    m_saveError = error;
    emit saveErrorChanged();
}

QString Backend::normalizeName(const QString &raw) const {
    return StateStore::normalizeName(raw);
}

bool Backend::validateName(const QString &normalized, const QString &ignoreId, QString *error) const {
    if (!StateStore::validateName(normalized, error))
        return false;
    const QString lowered = normalized.toCaseFolded();
    for (const Profile &existing : m_profiles) {
        if (existing.id == ignoreId)
            continue;
        if (existing.name.toCaseFolded() == lowered) {
            *error = tr("A profile with that name already exists.");
            return false;
        }
    }
    return true;
}

QString Backend::suggestCopyName(const QString &baseName) const {
    QString candidate = baseName + QStringLiteral(" copy");
    QString error;
    if (validateName(normalizeName(candidate), QString(), &error))
        return candidate;
    for (int n = 2; n < 100; ++n) {
        candidate = QStringLiteral("%1 copy %2").arg(baseName).arg(n);
        if (validateName(normalizeName(candidate), QString(), &error))
            return candidate;
    }
    return {};
}

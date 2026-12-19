#include "state_store.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSet>

#include <cerrno>
#include <cmath>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

const QLatin1String kBandSchema("10-band-v1");

class ScopedFd {
public:
    ScopedFd() = default;
    explicit ScopedFd(int fd) : m_fd(fd) {}
    ~ScopedFd() { reset(); }

    ScopedFd(const ScopedFd &) = delete;
    ScopedFd &operator=(const ScopedFd &) = delete;

    ScopedFd(ScopedFd &&other) noexcept : m_fd(other.m_fd) { other.m_fd = -1; }
    ScopedFd &operator=(ScopedFd &&other) noexcept {
        if (this != &other) {
            reset();
            m_fd = other.m_fd;
            other.m_fd = -1;
        }
        return *this;
    }

    int get() const { return m_fd; }
    bool valid() const { return m_fd >= 0; }
    void reset(int fd = -1) {
        if (m_fd >= 0)
            ::close(m_fd);
        m_fd = fd;
    }

private:
    int m_fd = -1;
};

bool hasExactKeys(const QJsonObject &obj, const QSet<QString> &expected) {
    if (obj.size() != expected.size())
        return false;
    for (const QString &key : expected)
        if (!obj.contains(key))
            return false;
    return true;
}

bool readStrictInt(const QJsonValue &value, int maxValue, int *out) {
    if (!value.isDouble())
        return false;
    const double number = value.toDouble();
    if (!std::isfinite(number) || std::floor(number) != number)
        return false;
    if (number < 1.0 || number > static_cast<double>(maxValue))
        return false;
    *out = static_cast<int>(number);
    return true;
}

bool readGains(const QJsonValue &value, QVector<double> *out) {
    if (!value.isArray())
        return false;
    const QJsonArray array = value.toArray();
    if (array.size() != StateStore::kBandCount)
        return false;
    QVector<double> gains;
    gains.reserve(StateStore::kBandCount);
    for (const QJsonValue &entry : array) {
        if (!entry.isDouble())
            return false;
        const double gain = entry.toDouble();
        if (!std::isfinite(gain) || gain < StateStore::kMinGain || gain > StateStore::kMaxGain)
            return false;
        gains.append(gain);
    }
    *out = gains;
    return true;
}

bool isValidCustomId(const QString &id) {
    if (id.isEmpty() || id.size() > 64 || id.startsWith(QLatin1String("factory-")))
        return false;
    for (const QChar ch : id) {
        const ushort code = ch.unicode();
        const bool ok = (code >= 'a' && code <= 'z') || (code >= 'A' && code <= 'Z')
                     || (code >= '0' && code <= '9') || code == '-' || code == '_';
        if (!ok)
            return false;
    }
    return true;
}

// Returns false if a numeric custom-<N> suffix overflows or exceeds kMaxCustomId - 1
// (meaning nextCustomId cannot advance past it without exceeding kMaxCustomId).
bool parseCustomIdSuffix(const QString &id, int *suffixOut) {
    *suffixOut = 0;
    if (!id.startsWith(QLatin1String("custom-")))
        return true;
    const QString tail = id.mid(7);
    if (tail.isEmpty())
        return true;
    for (const QChar ch : tail) {
        if (ch < QLatin1Char('0') || ch > QLatin1Char('9'))
            return true;
    }
    bool ok = false;
    const qlonglong value = tail.toLongLong(&ok);
    if (!ok || value < 1 || value >= StateStore::kMaxCustomId)
        return false;
    *suffixOut = static_cast<int>(value);
    return true;
}

bool fsyncFd(int fd) {
    while (::fsync(fd) != 0) {
        if (errno != EINTR)
            return false;
    }
    return true;
}

bool validateStoredState(const StateStore::StoredState &state,
                         const QVector<StateStore::FactoryIdentity> &factories,
                         QString *error) {
    if (state.nextCustomId < 1 || state.nextCustomId > StateStore::kMaxCustomId) {
        *error = StateStore::tr("Saved state is invalid and was left untouched.");
        return false;
    }
    if (state.customProfiles.size() > StateStore::kMaxCustomProfiles) {
        *error = StateStore::tr("Saved state exceeds the maximum profile limit.");
        return false;
    }
    if (state.gains.size() != StateStore::kBandCount) {
        *error = StateStore::tr("Saved state is invalid and was left untouched.");
        return false;
    }
    for (double gain : state.gains) {
        if (!std::isfinite(gain) || gain < StateStore::kMinGain || gain > StateStore::kMaxGain) {
            *error = StateStore::tr("Saved state is invalid and was left untouched.");
            return false;
        }
    }

    QSet<QString> knownIds;
    QSet<QString> knownNames;
    for (const auto &factory : factories) {
        knownIds.insert(factory.id);
        knownNames.insert(StateStore::normalizeName(factory.name).toCaseFolded());
    }

    QSet<QString> customIds;
    for (const auto &profile : state.customProfiles) {
        int suffix = 0;
        if (!isValidCustomId(profile.id) || !parseCustomIdSuffix(profile.id, &suffix)
            || knownIds.contains(profile.id) || customIds.contains(profile.id)) {
            *error = StateStore::tr("Saved state is invalid and was left untouched.");
            return false;
        }
        const QString normalized = StateStore::normalizeName(profile.name);
        QString nameError;
        if (normalized != profile.name || !StateStore::validateName(normalized, &nameError)) {
            *error = StateStore::tr("Saved state is invalid and was left untouched.");
            return false;
        }
        const QString folded = normalized.toCaseFolded();
        if (knownNames.contains(folded)) {
            *error = StateStore::tr("Saved state is invalid and was left untouched.");
            return false;
        }
        if (profile.gains.size() != StateStore::kBandCount) {
            *error = StateStore::tr("Saved state is invalid and was left untouched.");
            return false;
        }
        for (double gain : profile.gains) {
            if (!std::isfinite(gain) || gain < StateStore::kMinGain || gain > StateStore::kMaxGain) {
                *error = StateStore::tr("Saved state is invalid and was left untouched.");
                return false;
            }
        }
        customIds.insert(profile.id);
        knownIds.insert(profile.id);
        knownNames.insert(folded);
    }

    if (!state.activeProfileId.isEmpty() && !knownIds.contains(state.activeProfileId)) {
        *error = StateStore::tr("Saved state is invalid and was left untouched.");
        return false;
    }
    return true;
}

} // namespace

QString StateStore::defaultPath() {
    const QString xdg = qEnvironmentVariable("XDG_STATE_HOME");
    const QString base = (!xdg.isEmpty() && QDir::isAbsolutePath(xdg))
                       ? xdg
                       : QDir::homePath() + QStringLiteral("/.local/state");
    return QDir::cleanPath(base + QStringLiteral("/omasound/state.json"));
}

QString StateStore::normalizeName(const QString &raw) {
    return raw.normalized(QString::NormalizationForm_C).trimmed();
}

bool StateStore::validateName(const QString &normalized, QString *error) {
    if (normalized.isEmpty()) {
        if (error)
            *error = tr("Enter a profile name.");
        return false;
    }
    int codePoints = 0;
    for (int i = 0; i < normalized.size(); ++i) {
        const QChar ch = normalized[i];
        if (ch.category() == QChar::Other_Control) {
            if (error)
                *error = tr("Profile names cannot include control characters.");
            return false;
        }
        if (ch.isHighSurrogate() && i + 1 < normalized.size() && normalized[i + 1].isLowSurrogate())
            ++i;
        ++codePoints;
    }
    if (codePoints > 64) {
        if (error)
            *error = tr("Profile names must be 64 characters or fewer.");
        return false;
    }
    return true;
}

StateStore::StateStore(QString filePath) : m_filePath(std::move(filePath)) {}

StateStore::LoadResult StateStore::load(const QVector<FactoryIdentity> &factories) const {
    if (m_filePath.isEmpty())
        return {LoadStatus::Missing, {}, {}};

    const QFileInfo info(m_filePath);
    const QByteArray parentEncoded = QFile::encodeName(info.absolutePath());
    const QByteArray fileNameEncoded = QFile::encodeName(info.fileName());
    if (fileNameEncoded.isEmpty())
        return {LoadStatus::Error, {}, tr("Saved state file is not a regular file.")};

    // Pin the app-owned state directory without following symlinks, then open the leaf via openat.
    ScopedFd dirFd(::open(parentEncoded.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (!dirFd.valid()) {
        if (errno == ENOENT)
            return {LoadStatus::Missing, {}, {}};
        if (errno == ELOOP || errno == ENOTDIR)
            return {LoadStatus::Error, {}, tr("Saved state location is not a regular directory.")};
        return {LoadStatus::Error, {}, tr("Saved state could not be read and was left untouched.")};
    }

    ScopedFd fileFd(::openat(dirFd.get(), fileNameEncoded.constData(),
                             O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    if (!fileFd.valid()) {
        if (errno == ENOENT)
            return {LoadStatus::Missing, {}, {}};
        if (errno == ELOOP)
            return {LoadStatus::Error, {}, tr("Saved state file is a symlink and was left untouched.")};
        if (errno == EISDIR)
            return {LoadStatus::Error, {}, tr("Saved state file is not a regular file.")};
        return {LoadStatus::Error, {}, tr("Saved state could not be read and was left untouched.")};
    }

    struct stat fileStat {};
    if (::fstat(fileFd.get(), &fileStat) != 0)
        return {LoadStatus::Error, {}, tr("Saved state could not be read and was left untouched.")};
    if (!S_ISREG(fileStat.st_mode))
        return {LoadStatus::Error, {}, tr("Saved state file is not a regular file.")};
    if (fileStat.st_size < 0 || fileStat.st_size > kMaxDocumentBytes)
        return {LoadStatus::Error, {}, tr("Saved state file is too large.")};

    QByteArray bytes;
    bytes.reserve(static_cast<int>(fileStat.st_size));
    char buffer[8192];
    while (true) {
        const ssize_t n = ::read(fileFd.get(), buffer, sizeof(buffer));
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return {LoadStatus::Error, {}, tr("Saved state could not be read and was left untouched.")};
        }
        if (n == 0)
            break;
        if (bytes.size() + n > kMaxDocumentBytes)
            return {LoadStatus::Error, {}, tr("Saved state file is too large.")};
        bytes.append(buffer, static_cast<qsizetype>(n));
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return {LoadStatus::Error, {}, tr("Saved state is corrupted and was left untouched.")};

    const QJsonObject root = doc.object();
    static const QSet<QString> kRootKeys{
        QStringLiteral("schemaVersion"), QStringLiteral("bandSchema"), QStringLiteral("nextCustomId"),
        QStringLiteral("customProfiles"), QStringLiteral("effective"),
    };
    if (!hasExactKeys(root, kRootKeys))
        return {LoadStatus::Error, {}, tr("Saved state is invalid and was left untouched.")};

    int schemaVersion = 0;
    if (!readStrictInt(root.value(QStringLiteral("schemaVersion")), kMaxCustomId, &schemaVersion)
        || schemaVersion != kSchemaVersion)
        return {LoadStatus::Error, {}, tr("Saved state version is not supported.")};

    if (root.value(QStringLiteral("bandSchema")).toString() != kBandSchema)
        return {LoadStatus::Error, {}, tr("Saved state is invalid and was left untouched.")};

    StoredState state;
    if (!readStrictInt(root.value(QStringLiteral("nextCustomId")), kMaxCustomId, &state.nextCustomId))
        return {LoadStatus::Error, {}, tr("Saved state is invalid and was left untouched.")};

    const QJsonValue profilesValue = root.value(QStringLiteral("customProfiles"));
    if (!profilesValue.isArray())
        return {LoadStatus::Error, {}, tr("Saved state is invalid and was left untouched.")};
    const QJsonArray profilesArray = profilesValue.toArray();
    if (profilesArray.size() > kMaxCustomProfiles)
        return {LoadStatus::Error, {}, tr("Saved state exceeds the maximum profile limit.")};

    static const QSet<QString> kProfileKeys{
        QStringLiteral("id"), QStringLiteral("name"), QStringLiteral("eqEnabled"), QStringLiteral("gains"),
    };
    int maxSuffix = 0;
    state.customProfiles.reserve(profilesArray.size());
    for (const QJsonValue &entry : profilesArray) {
        if (!entry.isObject())
            return {LoadStatus::Error, {}, tr("Saved state is invalid and was left untouched.")};
        const QJsonObject obj = entry.toObject();
        if (!hasExactKeys(obj, kProfileKeys))
            return {LoadStatus::Error, {}, tr("Saved state is invalid and was left untouched.")};
        if (!obj.value(QStringLiteral("id")).isString() || !obj.value(QStringLiteral("name")).isString()
            || !obj.value(QStringLiteral("eqEnabled")).isBool())
            return {LoadStatus::Error, {}, tr("Saved state is invalid and was left untouched.")};

        StoredProfile profile;
        profile.id = obj.value(QStringLiteral("id")).toString();
        profile.name = obj.value(QStringLiteral("name")).toString();
        profile.eqEnabled = obj.value(QStringLiteral("eqEnabled")).toBool();
        if (!readGains(obj.value(QStringLiteral("gains")), &profile.gains))
            return {LoadStatus::Error, {}, tr("Saved state is invalid and was left untouched.")};
        int suffix = 0;
        if (!parseCustomIdSuffix(profile.id, &suffix))
            return {LoadStatus::Error, {}, tr("Saved state is invalid and was left untouched.")};
        maxSuffix = std::max(maxSuffix, suffix);
        state.customProfiles.append(std::move(profile));
    }
    if (state.nextCustomId <= maxSuffix)
        state.nextCustomId = maxSuffix + 1;

    const QJsonValue effectiveValue = root.value(QStringLiteral("effective"));
    if (!effectiveValue.isObject())
        return {LoadStatus::Error, {}, tr("Saved state is invalid and was left untouched.")};
    const QJsonObject effectiveObj = effectiveValue.toObject();
    static const QSet<QString> kEffectiveKeys{
        QStringLiteral("activeProfileId"), QStringLiteral("eqEnabled"), QStringLiteral("gains"),
    };
    if (!hasExactKeys(effectiveObj, kEffectiveKeys))
        return {LoadStatus::Error, {}, tr("Saved state is invalid and was left untouched.")};
    if (!effectiveObj.value(QStringLiteral("activeProfileId")).isString()
        || !effectiveObj.value(QStringLiteral("eqEnabled")).isBool())
        return {LoadStatus::Error, {}, tr("Saved state is invalid and was left untouched.")};

    state.activeProfileId = effectiveObj.value(QStringLiteral("activeProfileId")).toString();
    state.eqEnabled = effectiveObj.value(QStringLiteral("eqEnabled")).toBool();
    if (!readGains(effectiveObj.value(QStringLiteral("gains")), &state.gains))
        return {LoadStatus::Error, {}, tr("Saved state is invalid and was left untouched.")};

    QString validationError;
    if (!validateStoredState(state, factories, &validationError))
        return {LoadStatus::Error, {}, validationError};

    return {LoadStatus::Loaded, std::move(state), {}};
}

StateStore::SaveResult StateStore::save(const StoredState &state,
                                        const QVector<FactoryIdentity> &factories) const {
    if (m_filePath.isEmpty())
        return {true, {}};

    QString validationError;
    if (!validateStoredState(state, factories, &validationError))
        return {false, validationError};

    const QFileInfo info(m_filePath);
    const QString parentPath = info.absolutePath();
    const QString grandParentPath = QFileInfo(parentPath).absolutePath();
    const QByteArray parentEncoded = QFile::encodeName(parentPath);
    const QByteArray fileNameEncoded = QFile::encodeName(info.fileName());
    if (fileNameEncoded.isEmpty())
        return {false, tr("Saved state file is not a regular file.")};

    // Create only ancestor dirs via mkpath, then create the app-owned leaf dir
    // atomically with 0700 (never following a symlink, never calling path chmod).
    if (!grandParentPath.isEmpty() && !QDir().mkpath(grandParentPath))
        return {false, tr("Could not create the saved state directory.")};
    if (::mkdir(parentEncoded.constData(), 0700) != 0 && errno != EEXIST)
        return {false, tr("Could not create the saved state directory.")};

    ScopedFd dirFd(::open(parentEncoded.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (!dirFd.valid()) {
        if (errno == ELOOP || errno == ENOTDIR)
            return {false, tr("Saved state location is not a regular directory.")};
        return {false, tr("Could not save state to disk.")};
    }

    struct stat existingStat {};
    if (::fstatat(dirFd.get(), fileNameEncoded.constData(), &existingStat, AT_SYMLINK_NOFOLLOW) == 0) {
        if (S_ISLNK(existingStat.st_mode))
            return {false, tr("Saved state file is a symlink and was left untouched.")};
        if (!S_ISREG(existingStat.st_mode))
            return {false, tr("Saved state file is not a regular file.")};
    } else if (errno != ENOENT) {
        return {false, tr("Could not save state to disk.")};
    }

    QJsonArray profilesArray;
    for (const auto &profile : state.customProfiles) {
        QJsonArray gainsArray;
        for (double gain : profile.gains)
            gainsArray.append(gain);
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), profile.id);
        obj.insert(QStringLiteral("name"), profile.name);
        obj.insert(QStringLiteral("eqEnabled"), profile.eqEnabled);
        obj.insert(QStringLiteral("gains"), gainsArray);
        profilesArray.append(obj);
    }

    QJsonArray effectiveGains;
    for (double gain : state.gains)
        effectiveGains.append(gain);
    QJsonObject effectiveObj;
    effectiveObj.insert(QStringLiteral("activeProfileId"), state.activeProfileId);
    effectiveObj.insert(QStringLiteral("eqEnabled"), state.eqEnabled);
    effectiveObj.insert(QStringLiteral("gains"), effectiveGains);

    QJsonObject root;
    root.insert(QStringLiteral("schemaVersion"), kSchemaVersion);
    root.insert(QStringLiteral("bandSchema"), kBandSchema);
    root.insert(QStringLiteral("nextCustomId"), state.nextCustomId);
    root.insert(QStringLiteral("customProfiles"), profilesArray);
    root.insert(QStringLiteral("effective"), effectiveObj);

    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (payload.size() > kMaxDocumentBytes)
        return {false, tr("Saved state file is too large.")};

    QSaveFile file(m_filePath);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly))
        return {false, tr("Could not save state to disk.")};

    if (::fchmod(file.handle(), 0600) != 0
        || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        file.cancelWriting();
        return {false, tr("Could not save state to disk.")};
    }
    if (file.write(payload) != payload.size() || !file.flush() || !fsyncFd(file.handle())) {
        file.cancelWriting();
        return {false, tr("Could not save state to disk.")};
    }
    if (!file.commit())
        return {false, tr("Could not save state to disk.")};

    fsyncFd(dirFd.get());
    return {true, {}};
}

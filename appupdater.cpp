#include "appupdater.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
const QString MirrorSettingKey = QStringLiteral("settings/updateMirrorPrefix");
const QString DefaultMirrorPrefix = QStringLiteral("https://gh-proxy.com/");
const QString RepoBaseUrl = QStringLiteral("https://github.com/VarlarMorghulis/Vector_Link");
const QString DirectManifestUrl =
    QStringLiteral("https://github.com/VarlarMorghulis/Vector_Link/releases/latest/download/latest.json");
const QString GitHubLatestApiUrl =
    QStringLiteral("https://api.github.com/repos/VarlarMorghulis/Vector_Link/releases/latest");

bool isValidSha256Hex(const QString &text)
{
    if (text.size() != 64) {
        return false;
    }
    for (const QChar ch : text) {
        const ushort u = ch.unicode();
        const bool isDigit = (u >= '0' && u <= '9');
        const bool isLowerHex = (u >= 'a' && u <= 'f');
        const bool isUpperHex = (u >= 'A' && u <= 'F');
        if (!isDigit && !isLowerHex && !isUpperHex) {
            return false;
        }
    }
    return true;
}

QString extractSha256FromText(const QString &body)
{
    static const QRegularExpression labeledPattern(
        QStringLiteral("(?:sha256|sha-256)\\s*[:=]\\s*([0-9a-fA-F]{64})"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = labeledPattern.match(body);
    if (match.hasMatch()) {
        return match.captured(1).toLower();
    }
    return QString();
}

bool isDirectoryWritable(const QString &dirPath)
{
    QDir dir(dirPath);
    if (!dir.exists()) {
        return false;
    }
    const QString probePath = dir.filePath(
        QStringLiteral(".vl_write_probe_%1.tmp").arg(QCoreApplication::applicationPid()));
    QFile probe(probePath);
    if (!probe.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    probe.close();
    probe.remove();
    return true;
}
} // namespace

AppUpdater::AppUpdater(QObject *parent)
    : QObject(parent)
{
}

AppUpdater::~AppUpdater()
{
    cleanupActiveReply();
    cleanupPartFile();
}

QString AppUpdater::repositoryUrl()
{
    return RepoBaseUrl;
}

QString AppUpdater::releasesPageUrl()
{
    return RepoBaseUrl + QStringLiteral("/releases");
}

QVersionNumber AppUpdater::normalizeVersion(const QString &raw)
{
    QString cleaned = raw.trimmed();
    if (cleaned.isEmpty()) {
        return QVersionNumber();
    }

    static const QRegularExpression prefixPattern(
        QStringLiteral("^(?:vector[_\\-\\s]*link[_\\-\\s]*)?[vV]"),
        QRegularExpression::CaseInsensitiveOption);
    cleaned.remove(prefixPattern);
    cleaned = cleaned.trimmed();

    const int plusPos = cleaned.indexOf(QLatin1Char('+'));
    if (plusPos >= 0) {
        cleaned.truncate(plusPos);
    }

    // Convert numeric date-style hyphens (e.g. "2026-11" or "2026-11-1") into dots
    // while leaving pre-release suffixes like "-rc1" untouched.
    static const QRegularExpression numericHyphen(QStringLiteral("(?<=\\d)-(?=\\d)"));
    cleaned.replace(numericHyphen, QStringLiteral("."));

    qsizetype suffixIndex = 0;
    const QVersionNumber parsed = QVersionNumber::fromString(cleaned, &suffixIndex);
    if (parsed.isNull()) {
        return QVersionNumber();
    }

    QVector<int> segments = parsed.segments();
    while (segments.size() < 3) {
        segments.append(0);
    }
    return QVersionNumber(segments);
}

QString AppUpdater::formatDisplayVersion(const QString &raw)
{
    const QVersionNumber normalized = normalizeVersion(raw);
    if (normalized.isNull()) {
        QString fallback = raw.trimmed();
        if (fallback.startsWith(QLatin1Char('v')) || fallback.startsWith(QLatin1Char('V'))) {
            fallback.remove(0, 1);
        }
        return fallback;
    }
    return normalized.toString();
}

bool AppUpdater::isNewerVersion(const QString &remoteVersion, const QString &localVersion)
{
    const QVersionNumber remoteNorm = normalizeVersion(remoteVersion);
    const QVersionNumber localNorm = normalizeVersion(localVersion);
    if (remoteNorm.isNull() || localNorm.isNull()) {
        return false;
    }
    return QVersionNumber::compare(remoteNorm, localNorm) > 0;
}

QString AppUpdater::applyMirrorPrefix(const QString &mirrorPrefix, const QString &targetUrl)
{
    QString prefix = mirrorPrefix.trimmed();
    const QString target = targetUrl.trimmed();
    if (prefix.isEmpty() || target.isEmpty()) {
        return target;
    }
    if (!prefix.endsWith(QLatin1Char('/'))) {
        prefix.append(QLatin1Char('/'));
    }
    if (target.startsWith(prefix, Qt::CaseInsensitive)) {
        return target;
    }
    const bool isGitHubHost =
        target.startsWith(QStringLiteral("https://github.com/"), Qt::CaseInsensitive) ||
        target.startsWith(QStringLiteral("https://raw.githubusercontent.com/"), Qt::CaseInsensitive) ||
        target.startsWith(QStringLiteral("https://objects.githubusercontent.com/"), Qt::CaseInsensitive);
    if (!isGitHubHost) {
        return target;
    }
    return prefix + target;
}

bool AppUpdater::parseLatestJson(const QByteArray &jsonBytes,
                                 UpdateReleaseInfo *outInfo,
                                 QString *errorOut)
{
    if (!outInfo) {
        return false;
    }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid manifest JSON");
        }
        return false;
    }

    const QJsonObject obj = doc.object();
    const QString rawVersion = obj.value(QStringLiteral("version")).toString().trimmed();
    const QString rawTag = obj.value(QStringLiteral("tag")).toString().trimmed();
    const QString versionSource = !rawVersion.isEmpty() ? rawVersion : rawTag;
    const QVersionNumber norm = normalizeVersion(versionSource);
    if (norm.isNull()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Missing or invalid version in manifest");
        }
        return false;
    }

    const QString downloadUrl = obj.value(QStringLiteral("download_url")).toString().trimmed();
    const QUrl parsedUrl(downloadUrl);
    if (downloadUrl.isEmpty() || !parsedUrl.isValid() ||
        (parsedUrl.scheme() != QLatin1String("https") && parsedUrl.scheme() != QLatin1String("http"))) {
        if (errorOut) {
            *errorOut = QStringLiteral("Missing or invalid download_url in manifest");
        }
        return false;
    }

    QString sha256 = obj.value(QStringLiteral("sha256")).toString().trimmed().toLower();
    if (sha256.startsWith(QStringLiteral("sha256:"))) {
        sha256 = sha256.mid(7).trimmed();
    }
    if (!sha256.isEmpty() && !isValidSha256Hex(sha256)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid sha256 format in manifest");
        }
        return false;
    }

    UpdateReleaseInfo info;
    info.version = norm.toString();
    info.tagName = !rawTag.isEmpty() ? rawTag : (QStringLiteral("v") + info.version);
    info.publishedAt = obj.value(QStringLiteral("published_at")).toString().trimmed();
    info.downloadUrl = downloadUrl;
    info.sha256 = sha256;
    info.fileSize = qMax<qint64>(0, static_cast<qint64>(obj.value(QStringLiteral("size")).toDouble(0)));
    info.releaseNotes = obj.value(QStringLiteral("notes")).toString();
    info.htmlUrl = obj.value(QStringLiteral("html_url")).toString().trimmed();
    if (info.htmlUrl.isEmpty()) {
        info.htmlUrl = RepoBaseUrl + QStringLiteral("/releases/tag/") + info.tagName;
    }

    *outInfo = info;
    return true;
}

bool AppUpdater::parseGitHubReleaseJson(const QByteArray &jsonBytes,
                                        UpdateReleaseInfo *outInfo,
                                        QString *errorOut)
{
    if (!outInfo) {
        return false;
    }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid GitHub release JSON");
        }
        return false;
    }

    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("draft")).toBool(false)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Latest release is a draft");
        }
        return false;
    }

    const QString tagName = root.value(QStringLiteral("tag_name")).toString().trimmed();
    const QString releaseName = root.value(QStringLiteral("name")).toString().trimmed();
    QVersionNumber norm = normalizeVersion(tagName);
    if (norm.isNull()) {
        norm = normalizeVersion(releaseName);
    }
    if (norm.isNull()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid version tag in GitHub release");
        }
        return false;
    }

    const QJsonArray assets = root.value(QStringLiteral("assets")).toArray();
    QJsonObject chosenAsset;
    int bestScore = -1;
    for (const QJsonValue &val : assets) {
        const QJsonObject asset = val.toObject();
        const QString name = asset.value(QStringLiteral("name")).toString();
        if (!name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
            continue;
        }
        int score = 1;
        if (name.compare(QStringLiteral("Vector_Link.exe"), Qt::CaseInsensitive) == 0) {
            score = 3;
        } else if (name.contains(QStringLiteral("Vector"), Qt::CaseInsensitive)) {
            score = 2;
        }
        if (score > bestScore) {
            bestScore = score;
            chosenAsset = asset;
        }
    }

    if (bestScore < 0) {
        if (errorOut) {
            *errorOut = QStringLiteral("No Windows executable asset in GitHub release");
        }
        return false;
    }

    const QString downloadUrl =
        chosenAsset.value(QStringLiteral("browser_download_url")).toString().trimmed();
    if (downloadUrl.isEmpty() || !QUrl(downloadUrl).isValid()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Missing browser_download_url in GitHub asset");
        }
        return false;
    }

    QString sha256;
    const QString digest = chosenAsset.value(QStringLiteral("digest")).toString().trimmed();
    if (digest.startsWith(QStringLiteral("sha256:"), Qt::CaseInsensitive)) {
        const QString candidate = digest.mid(7).trimmed().toLower();
        if (isValidSha256Hex(candidate)) {
            sha256 = candidate;
        }
    }
    const QString body = root.value(QStringLiteral("body")).toString();
    if (sha256.isEmpty()) {
        sha256 = extractSha256FromText(body);
    }

    UpdateReleaseInfo info;
    info.version = norm.toString();
    info.tagName = !tagName.isEmpty() ? tagName : (QStringLiteral("v") + info.version);
    info.publishedAt = root.value(QStringLiteral("published_at")).toString().trimmed();
    info.downloadUrl = downloadUrl;
    info.sha256 = sha256;
    info.fileSize = qMax<qint64>(0, static_cast<qint64>(chosenAsset.value(QStringLiteral("size")).toDouble(0)));
    info.releaseNotes = body;
    info.htmlUrl = root.value(QStringLiteral("html_url")).toString().trimmed();
    if (info.htmlUrl.isEmpty()) {
        info.htmlUrl = RepoBaseUrl + QStringLiteral("/releases/tag/") + info.tagName;
    }

    *outInfo = info;
    return true;
}

bool AppUpdater::verifyPeAndSha256(const QString &filePath,
                                   const QString &expectedSha256,
                                   qint64 expectedSize,
                                   QString *actualSha256Out,
                                   QString *errorOut)
{
    QFile file(filePath);
    if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
        if (errorOut) {
            *errorOut = QStringLiteral("\u65e0\u6cd5\u8bfb\u53d6\u5df2\u4e0b\u8f7d\u7684\u5b89\u88c5\u5305\u6587\u4ef6\u3002");
        }
        return false;
    }

    if (expectedSize > 0 && file.size() != expectedSize) {
        if (errorOut) {
            *errorOut = QStringLiteral("\u5b89\u88c5\u5305\u5927\u5c0f\u4e0e\u6e05\u5355\u4e0d\u4e00\u81f4\uff0c\u4e0b\u8f7d\u53ef\u80fd\u672a\u5b8c\u6574\u7ed3\u675f\u3002");
        }
        return false;
    }

    const QByteArray header = file.peek(2);
    if (header.size() < 2 || header.at(0) != 'M' || header.at(1) != 'Z') {
        if (errorOut) {
            *errorOut = QStringLiteral("\u5b89\u88c5\u5305\u6587\u4ef6\u683c\u5f0f\u65e0\u6548\uff08\u975e\u6709\u6548\u7684 Windows \u53ef\u6267\u884c\u7a0b\u5e8f\uff09\u3002");
        }
        return false;
    }

    const QString cleanExpected = expectedSha256.trimmed().toLower();
    if (cleanExpected.isEmpty() || !isValidSha256Hex(cleanExpected)) {
        if (errorOut) {
            *errorOut = QStringLiteral("\u672a\u63d0\u4f9b\u5b89\u88c5\u5305 SHA-256 \u6821\u9a8c\u503c\uff0c\u5df2\u62d2\u7edd\u81ea\u52a8\u8986\u76d6\u66f4\u65b0\u3002");
        }
        return false;
    }

    QCryptographicHash hasher(QCryptographicHash::Sha256);
    if (!hasher.addData(&file)) {
        if (errorOut) {
            *errorOut = QStringLiteral("\u8ba1\u7b97\u5b89\u88c5\u5305 SHA-256 \u65f6\u53d1\u751f\u8bfb\u53d6\u9519\u8bef\u3002");
        }
        return false;
    }

    const QString actualHex = QString::fromLatin1(hasher.result().toHex()).toLower();
    if (actualSha256Out) {
        *actualSha256Out = actualHex;
    }
    if (actualHex != cleanExpected) {
        if (errorOut) {
            *errorOut = QStringLiteral("\u5b89\u88c5\u5305 SHA-256 \u6821\u9a8c\u4e0d\u5339\u914d\uff0c\u5df2\u7ec8\u6b62\u66f4\u65b0\u3002");
        }
        return false;
    }
    return true;
}

QString AppUpdater::currentVersion() const
{
    if (!m_localVersionOverride.isEmpty()) {
        return formatDisplayVersion(m_localVersionOverride);
    }
    const QString appVer = QCoreApplication::applicationVersion();
    if (!appVer.isEmpty()) {
        return formatDisplayVersion(appVer);
    }
#ifdef VECTOR_LINK_VERSION
    return formatDisplayVersion(QStringLiteral(VECTOR_LINK_VERSION));
#else
    return QStringLiteral("2026.11.0");
#endif
}

void AppUpdater::setLocalVersionOverride(const QString &version)
{
    m_localVersionOverride = version.trimmed();
}

QNetworkAccessManager *AppUpdater::ensureNetworkManager()
{
    if (!m_network) {
        m_network = new QNetworkAccessManager(this);
        m_network->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    }
    if (!m_requestTimer) {
        m_requestTimer = new QTimer(this);
        m_requestTimer->setSingleShot(true);
        connect(m_requestTimer, &QTimer::timeout, this, [this]() {
            if (m_activeReply) {
                m_requestTimedOut = true;
                m_activeReply->abort();
            }
        });
    }
    return m_network;
}

QString AppUpdater::configuredMirrorPrefix() const
{
    const QString envMirror = qEnvironmentVariable("VECTOR_LINK_UPDATE_MIRROR");
    if (!envMirror.isNull()) {
        return envMirror.trimmed();
    }
    QSettings settings;
    return settings.value(MirrorSettingKey, DefaultMirrorPrefix).toString().trimmed();
}

void AppUpdater::setState(State nextState, const QString &error)
{
    m_errorMessage = error;
    if (m_state == nextState && error.isEmpty()) {
        emit stateChanged(m_state);
        return;
    }
    m_state = nextState;
    emit stateChanged(m_state);
}

void AppUpdater::cleanupActiveReply()
{
    if (m_requestTimer) {
        m_requestTimer->stop();
    }
    if (m_activeReply) {
        m_activeReply->disconnect(this);
        if (m_activeReply->isRunning()) {
            m_activeReply->abort();
        }
        m_activeReply->deleteLater();
        m_activeReply = nullptr;
    }
}

void AppUpdater::cleanupPartFile()
{
    if (m_partFile) {
        if (m_partFile->isOpen()) {
            m_partFile->close();
        }
        delete m_partFile;
        m_partFile = nullptr;
    }
    if (!m_partFilePath.isEmpty()) {
        QFile::remove(m_partFilePath);
        m_partFilePath.clear();
    }
}

void AppUpdater::checkForUpdates(bool silent)
{
    if (m_state == State::Checking || m_state == State::Downloading) {
        return;
    }

    cleanupActiveReply();
    m_lastCheckSilent = silent;
    m_checkQueue.clear();
    m_checkIndex = 0;

    const QString customManifestUrl = qEnvironmentVariable("VECTOR_LINK_UPDATE_MANIFEST_URL").trimmed();
    if (!customManifestUrl.isEmpty()) {
        m_checkQueue.append({QUrl(customManifestUrl), MetadataFormat::LatestJson, 6000});
    } else {
        m_checkQueue.append({QUrl(DirectManifestUrl), MetadataFormat::LatestJson, 6000});
        m_checkQueue.append({QUrl(GitHubLatestApiUrl), MetadataFormat::GitHubApi, 6000});
        const QString mirror = configuredMirrorPrefix();
        if (!mirror.isEmpty()) {
            const QString mirroredUrl = applyMirrorPrefix(mirror, DirectManifestUrl);
            if (mirroredUrl != DirectManifestUrl) {
                m_checkQueue.append({QUrl(mirroredUrl), MetadataFormat::LatestJson, 8000});
            }
        }
    }

    setState(State::Checking);
    tryNextCheckEndpoint();
}

void AppUpdater::tryNextCheckEndpoint()
{
    if (m_checkIndex >= m_checkQueue.size()) {
        if (m_lastCheckSilent) {
            setState(m_releaseInfo.isValid() && isNewerVersion(m_releaseInfo.version, currentVersion())
                         ? State::UpdateAvailable
                         : State::Idle);
        } else {
            setState(State::Error,
                     QStringLiteral("\u68c0\u67e5\u66f4\u65b0\u5931\u8d25\uff1a\u7f51\u7edc\u8fde\u63a5\u8d85\u65f6\u6216\u65e0\u6cd5\u8bbf\u95ee\u66f4\u65b0\u6e90\uff0c\u8bf7\u7a0d\u540e\u91cd\u8bd5\u3002"));
        }
        return;
    }

    QNetworkAccessManager *manager = ensureNetworkManager();
    const CheckEndpoint endpoint = m_checkQueue.at(m_checkIndex);

    QNetworkRequest req(endpoint.url);
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("Vector-Link-Updater/%1").arg(currentVersion()));
    if (endpoint.format == MetadataFormat::GitHubApi) {
        req.setRawHeader("Accept", "application/vnd.github+json");
    } else {
        req.setRawHeader("Accept", "application/json");
    }

    m_requestTimedOut = false;
    m_activeReply = manager->get(req);
    connect(m_activeReply, &QNetworkReply::finished, this, &AppUpdater::handleCheckReplyFinished);
    m_requestTimer->start(endpoint.timeoutMs);
}

void AppUpdater::handleCheckReplyFinished()
{
    if (!m_activeReply) {
        return;
    }
    if (m_requestTimer) {
        m_requestTimer->stop();
    }

    QNetworkReply *reply = m_activeReply;
    m_activeReply = nullptr;

    const CheckEndpoint endpoint = m_checkQueue.value(m_checkIndex);
    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QNetworkReply::NetworkError netErr = reply->error();
    const QByteArray payload = reply->readAll();
    reply->deleteLater();

    // If GitHub REST API explicitly returns 404 Not Found, the repository is reachable
    // and simply has no published releases yet -> treat cleanly as UpToDate.
    if (endpoint.format == MetadataFormat::GitHubApi && httpStatus == 404) {
        setState(m_lastCheckSilent ? State::Idle : State::UpToDate);
        return;
    }

    if (netErr == QNetworkReply::NoError && httpStatus >= 200 && httpStatus < 300) {
        UpdateReleaseInfo parsed;
        const bool ok = (endpoint.format == MetadataFormat::LatestJson)
                            ? parseLatestJson(payload, &parsed)
                            : parseGitHubReleaseJson(payload, &parsed);
        if (ok && parsed.isValid()) {
            m_releaseInfo = parsed;
            if (isNewerVersion(parsed.version, currentVersion())) {
                // Clear stale downloaded path if version changed
                if (!m_downloadedFilePath.isEmpty() &&
                    !m_downloadedFilePath.contains(parsed.version)) {
                    m_downloadedFilePath.clear();
                }
                setState(State::UpdateAvailable);
                emit updateDetected(m_releaseInfo);
            } else {
                setState(m_lastCheckSilent ? State::Idle : State::UpToDate);
            }
            return;
        }
    }

    ++m_checkIndex;
    tryNextCheckEndpoint();
}

void AppUpdater::startDownload()
{
    if (!m_releaseInfo.isValid() || m_state == State::Downloading) {
        return;
    }

    if (m_releaseInfo.sha256.trimmed().isEmpty()) {
        setState(State::Error,
                 QStringLiteral("\u672a\u63d0\u4f9b\u5b89\u88c5\u5305 SHA-256 \u6821\u9a8c\u503c\uff0c\u5df2\u62d2\u7edd\u81ea\u52a8\u8986\u76d6\u66f4\u65b0\u3002"));
        return;
    }

    // Reuse already-verified package if still intact on disk
    if (!m_downloadedFilePath.isEmpty() && QFileInfo::exists(m_downloadedFilePath)) {
        if (verifyPeAndSha256(m_downloadedFilePath, m_releaseInfo.sha256, m_releaseInfo.fileSize)) {
            setState(State::ReadyToInstall);
            return;
        }
        m_downloadedFilePath.clear();
    }

    const QString mirror = configuredMirrorPrefix();
    const bool canFallbackToMirror =
        !mirror.isEmpty() &&
        applyMirrorPrefix(mirror, m_releaseInfo.downloadUrl) != m_releaseInfo.downloadUrl;

    m_downloadCancelled = false;
    startDownloadFromUrl(QUrl(m_releaseInfo.downloadUrl), canFallbackToMirror);
}

void AppUpdater::startDownloadFromUrl(const QUrl &url, bool allowMirrorFallback)
{
    cleanupActiveReply();
    cleanupPartFile();

    const QString tempRoot = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                                 .filePath(QStringLiteral("Vector_Link_Update"));
    if (!QDir().mkpath(tempRoot)) {
        setState(State::Error, QStringLiteral("\u65e0\u6cd5\u521b\u5efa\u4e34\u65f6\u66f4\u65b0\u76ee\u5f55\u3002"));
        return;
    }

    const QString targetName = QStringLiteral("Vector_Link_%1.exe").arg(m_releaseInfo.version);
    const QString finalPath = QDir(tempRoot).filePath(targetName);
    m_partFilePath = finalPath + QStringLiteral(".part");
    QFile::remove(m_partFilePath);

    m_partFile = new QFile(m_partFilePath);
    if (!m_partFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        delete m_partFile;
        m_partFile = nullptr;
        m_partFilePath.clear();
        setState(State::Error, QStringLiteral("\u65e0\u6cd5\u5199\u5165\u4e34\u65f6\u5b89\u88c5\u5305\u6587\u4ef6\u3002"));
        return;
    }

    m_downloadHasher.reset();
    m_bytesReceived = 0;
    m_bytesTotal = m_releaseInfo.fileSize;
    m_downloadPercent = 0;
    m_downloadAllowMirrorRetry = allowMirrorFallback;
    m_requestTimedOut = false;

    QNetworkAccessManager *manager = ensureNetworkManager();
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("Vector-Link-Updater/%1").arg(currentVersion()));

    m_activeReply = manager->get(req);
    connect(m_activeReply, &QNetworkReply::readyRead, this, &AppUpdater::handleDownloadReadyRead);
    connect(m_activeReply, &QNetworkReply::downloadProgress, this,
            [this](qint64 received, qint64 total) {
                if (m_requestTimer) {
                    // Refresh stall watchdog on active byte progress (20s idle stall timeout)
                    m_requestTimer->start(20000);
                }
                m_bytesReceived = received;
                if (total > 0) {
                    m_bytesTotal = total;
                }
                if (m_bytesTotal > 0) {
                    m_downloadPercent = qBound(0, static_cast<int>((received * 100) / m_bytesTotal), 100);
                }
                emit downloadProgressChanged(m_bytesReceived, m_bytesTotal, m_downloadPercent);
            });
    connect(m_activeReply, &QNetworkReply::finished, this, &AppUpdater::handleDownloadFinished);

    // Initial connection / stall watchdog: 15s
    m_requestTimer->start(15000);
    setState(State::Downloading);
    emit downloadProgressChanged(0, m_bytesTotal, 0);
}

void AppUpdater::handleDownloadReadyRead()
{
    if (!m_activeReply || !m_partFile) {
        return;
    }
    const QByteArray chunk = m_activeReply->readAll();
    if (chunk.isEmpty()) {
        return;
    }
    if (m_partFile->write(chunk) != chunk.size()) {
        m_activeReply->abort();
        return;
    }
    m_downloadHasher.addData(chunk);
}

void AppUpdater::handleDownloadFinished()
{
    if (!m_activeReply) {
        return;
    }
    if (m_requestTimer) {
        m_requestTimer->stop();
    }

    handleDownloadReadyRead();

    QNetworkReply *reply = m_activeReply;
    m_activeReply = nullptr;

    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QNetworkReply::NetworkError netErr = reply->error();
    reply->deleteLater();

    if (m_downloadCancelled) {
        cleanupPartFile();
        setState(m_releaseInfo.isValid() ? State::UpdateAvailable : State::Idle);
        return;
    }

    if (netErr != QNetworkReply::NoError || (httpStatus != 0 && (httpStatus < 200 || httpStatus >= 300))) {
        cleanupPartFile();
        if (m_downloadAllowMirrorRetry) {
            const QString mirrored =
                applyMirrorPrefix(configuredMirrorPrefix(), m_releaseInfo.downloadUrl);
            startDownloadFromUrl(QUrl(mirrored), false);
            return;
        }
        setState(State::Error,
                 QStringLiteral("\u5b89\u88c5\u5305\u4e0b\u8f7d\u5931\u8d25\uff0c\u8bf7\u68c0\u67e5\u7f51\u7edc\u8fde\u63a5\u540e\u91cd\u8bd5\u3002"));
        return;
    }

    if (m_partFile) {
        m_partFile->flush();
        m_partFile->close();
        delete m_partFile;
        m_partFile = nullptr;
    }

    QString verifyError;
    if (!verifyPeAndSha256(m_partFilePath, m_releaseInfo.sha256, m_releaseInfo.fileSize, nullptr, &verifyError)) {
        cleanupPartFile();
        setState(State::Error, verifyError);
        return;
    }

    QString finalPath = m_partFilePath;
    if (finalPath.endsWith(QStringLiteral(".part"))) {
        finalPath.chop(5);
    }
    QFile::remove(finalPath);
    if (!QFile::rename(m_partFilePath, finalPath)) {
        cleanupPartFile();
        setState(State::Error, QStringLiteral("\u65e0\u6cd5\u4fdd\u5b58\u6821\u9a8c\u540e\u7684\u66f4\u65b0\u5b89\u88c5\u5305\u3002"));
        return;
    }

    m_partFilePath.clear();
    m_downloadedFilePath = finalPath;
    m_downloadPercent = 100;
    emit downloadProgressChanged(m_bytesReceived, qMax(m_bytesReceived, m_bytesTotal), 100);
    setState(State::ReadyToInstall);
}

void AppUpdater::cancelDownload()
{
    if (m_state != State::Downloading) {
        return;
    }
    m_downloadCancelled = true;
    if (m_activeReply) {
        m_activeReply->abort();
    } else {
        cleanupPartFile();
        setState(m_releaseInfo.isValid() ? State::UpdateAvailable : State::Idle);
    }
}

AppUpdater::InstallResult AppUpdater::launchUpdateInstaller(QString *errorOut)
{
    if (m_downloadedFilePath.isEmpty() || !QFileInfo::exists(m_downloadedFilePath)) {
        if (errorOut) {
            *errorOut = QStringLiteral("\u672a\u627e\u5230\u5df2\u4e0b\u8f7d\u7684\u66f4\u65b0\u5305\uff0c\u8bf7\u91cd\u65b0\u4e0b\u8f7d\u3002");
        }
        return InstallResult::Failed;
    }

    QString verifyError;
    if (!verifyPeAndSha256(m_downloadedFilePath, m_releaseInfo.sha256, m_releaseInfo.fileSize, nullptr, &verifyError)) {
        if (errorOut) {
            *errorOut = verifyError;
        }
        return InstallResult::Failed;
    }

    const QString outerLauncherExe = qEnvironmentVariable("VECTOR_LINK_LAUNCHER_EXE").trimmed();
    const qint64 outerLauncherPid = qEnvironmentVariable("VECTOR_LINK_LAUNCHER_PID").toLongLong();
    const QString appDir = QCoreApplication::applicationDirPath();

    // Safeguard developer CMake build directory when not launched via outer single-EXE wrapper
    if (outerLauncherExe.isEmpty() &&
        QFileInfo::exists(QDir(appDir).filePath(QStringLiteral("CMakeCache.txt")))) {
        return InstallResult::DevBuildProtected;
    }

    const QString targetExe = !outerLauncherExe.isEmpty()
                                  ? QDir::toNativeSeparators(outerLauncherExe)
                                  : QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    const QString sourceExe = QDir::toNativeSeparators(m_downloadedFilePath);
    const QString targetDir = QFileInfo(targetExe).absolutePath();
    const bool needsElevation = !isDirectoryWritable(targetDir);

    const QString localAppData =
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString cacheRoot = !localAppData.isEmpty()
                                  ? QDir::toNativeSeparators(QDir(localAppData).filePath(QStringLiteral("Vector_Link_Package")))
                                  : QString();

    const QString scriptDir = QFileInfo(m_downloadedFilePath).absolutePath();
    const QString scriptPath = QDir(scriptDir).filePath(
        QStringLiteral("apply_update_%1.ps1").arg(QCoreApplication::applicationPid()));

    // Pure-ASCII PowerShell update script; Unicode paths are passed cleanly via process environment
    // (or UTF-8 JSON config file when elevated via UAC RunAs).
    const QString configJsonPath = QDir(scriptDir).filePath(
        QStringLiteral("apply_update_%1.json").arg(QCoreApplication::applicationPid()));

    QJsonObject cfg;
    cfg.insert(QStringLiteral("target"), targetExe);
    cfg.insert(QStringLiteral("source"), sourceExe);
    cfg.insert(QStringLiteral("innerPid"), QCoreApplication::applicationPid());
    cfg.insert(QStringLiteral("outerPid"), outerLauncherPid);
    cfg.insert(QStringLiteral("cacheRoot"), cacheRoot);
    cfg.insert(QStringLiteral("relaunch"), !outerLauncherExe.isEmpty() || !needsElevation);

    {
        QSaveFile cfgFile(configJsonPath);
        if (!cfgFile.open(QIODevice::WriteOnly) ||
            cfgFile.write(QJsonDocument(cfg).toJson(QJsonDocument::Compact)) < 0 ||
            !cfgFile.commit()) {
            if (errorOut) {
                *errorOut = QStringLiteral("\u65e0\u6cd5\u5199\u5165\u66f4\u65b0\u914d\u7f6e\u6587\u4ef6\u3002");
            }
            return InstallResult::Failed;
        }
    }

    const QByteArray psScript =
        "$ErrorActionPreference = 'Stop'\r\n"
        "$cfgPath = $args[0]\r\n"
        "$cfg = Get-Content -LiteralPath $cfgPath -Raw -Encoding UTF8 | ConvertFrom-Json\r\n"
        "$target = [string]$cfg.target\r\n"
        "$source = [string]$cfg.source\r\n"
        "$innerPid = [int64]$cfg.innerPid\r\n"
        "$outerPid = [int64]$cfg.outerPid\r\n"
        "$cacheRoot = [string]$cfg.cacheRoot\r\n"
        "\r\n"
        "for ($i = 0; $i -lt 100; $i++) {\r\n"
        "    $alive = $false\r\n"
        "    if ($innerPid -gt 0 -and (Get-Process -Id $innerPid -ErrorAction SilentlyContinue)) { $alive = $true }\r\n"
        "    if ($outerPid -gt 0 -and (Get-Process -Id $outerPid -ErrorAction SilentlyContinue)) { $alive = $true }\r\n"
        "    if (-not $alive) { break }\r\n"
        "    Start-Sleep -Milliseconds 150\r\n"
        "}\r\n"
        "\r\n"
        "$backup = \"$target.bak\"\r\n"
        "$replaced = $false\r\n"
        "for ($attempt = 0; $attempt -lt 25; $attempt++) {\r\n"
        "    try {\r\n"
        "        if (Test-Path -LiteralPath $backup) {\r\n"
        "            Remove-Item -LiteralPath $backup -Force -ErrorAction SilentlyContinue\r\n"
        "        }\r\n"
        "        if (Test-Path -LiteralPath $target) {\r\n"
        "            Move-Item -LiteralPath $target -Destination $backup -Force\r\n"
        "        }\r\n"
        "        Copy-Item -LiteralPath $source -Destination $target -Force\r\n"
        "        $replaced = $true\r\n"
        "        break\r\n"
        "    } catch {\r\n"
        "        if ((-not (Test-Path -LiteralPath $target)) -and (Test-Path -LiteralPath $backup)) {\r\n"
        "            Move-Item -LiteralPath $backup -Destination $target -Force -ErrorAction SilentlyContinue\r\n"
        "        }\r\n"
        "        Start-Sleep -Milliseconds 250\r\n"
        "    }\r\n"
        "}\r\n"
        "\r\n"
        "if ($replaced) {\r\n"
        "    Remove-Item -LiteralPath $backup -Force -ErrorAction SilentlyContinue\r\n"
        "    Remove-Item -LiteralPath $source -Force -ErrorAction SilentlyContinue\r\n"
        "    if ($cacheRoot -and (Test-Path -LiteralPath $cacheRoot)) {\r\n"
        "        Get-ChildItem -LiteralPath $cacheRoot -Directory -ErrorAction SilentlyContinue | ForEach-Object {\r\n"
        "            Remove-Item -LiteralPath $_.FullName -Recurse -Force -ErrorAction SilentlyContinue\r\n"
        "        }\r\n"
        "    }\r\n"
        "    $workDir = Split-Path -Parent $target\r\n"
        "    Start-Process -FilePath $target -WorkingDirectory $workDir\r\n"
        "}\r\n"
        "Remove-Item -LiteralPath $cfgPath -Force -ErrorAction SilentlyContinue\r\n"
        "Remove-Item -LiteralPath $MyInvocation.MyCommand.Path -Force -ErrorAction SilentlyContinue\r\n";

    {
        QSaveFile scriptFile(scriptPath);
        if (!scriptFile.open(QIODevice::WriteOnly) ||
            scriptFile.write(psScript) != psScript.size() ||
            !scriptFile.commit()) {
            QFile::remove(configJsonPath);
            if (errorOut) {
                *errorOut = QStringLiteral("\u65e0\u6cd5\u521b\u5efa\u66f4\u65b0\u811a\u672c\u6587\u4ef6\u3002");
            }
            return InstallResult::Failed;
        }
    }

    QProcess proc;
    proc.setProgram(QStringLiteral("powershell.exe"));
    if (needsElevation) {
        const QString escapedScript = QDir::toNativeSeparators(scriptPath).replace(QLatin1Char('\''), QStringLiteral("''"));
        const QString escapedCfg = QDir::toNativeSeparators(configJsonPath).replace(QLatin1Char('\''), QStringLiteral("''"));
        const QString elevateCmd = QStringLiteral(
            "Start-Process -FilePath 'powershell.exe' -Verb RunAs -WindowStyle Hidden "
            "-ArgumentList @('-NoProfile','-ExecutionPolicy','Bypass','-WindowStyle','Hidden','-File','%1','%2')")
            .arg(escapedScript, escapedCfg);
        proc.setArguments({
            QStringLiteral("-NoProfile"),
            QStringLiteral("-ExecutionPolicy"),
            QStringLiteral("Bypass"),
            QStringLiteral("-WindowStyle"),
            QStringLiteral("Hidden"),
            QStringLiteral("-Command"),
            elevateCmd,
        });
    } else {
        proc.setArguments({
            QStringLiteral("-NoProfile"),
            QStringLiteral("-ExecutionPolicy"),
            QStringLiteral("Bypass"),
            QStringLiteral("-WindowStyle"),
            QStringLiteral("Hidden"),
            QStringLiteral("-File"),
            QDir::toNativeSeparators(scriptPath),
            QDir::toNativeSeparators(configJsonPath),
        });
    }
    proc.setWorkingDirectory(scriptDir);
#ifdef Q_OS_WIN
    proc.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif

    if (!proc.startDetached()) {
        QFile::remove(scriptPath);
        QFile::remove(configJsonPath);
        if (errorOut) {
            *errorOut = QStringLiteral("\u65e0\u6cd5\u542f\u52a8\u66f4\u65b0\u66ff\u6362\u7a0b\u5e8f\u3002");
        }
        return InstallResult::Failed;
    }

    return InstallResult::StartedAndShouldQuit;
}

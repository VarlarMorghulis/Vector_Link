#ifndef APPUPDATER_H
#define APPUPDATER_H

#include <QByteArray>
#include <QCryptographicHash>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVector>
#include <QVersionNumber>

class QFile;
class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

struct UpdateReleaseInfo
{
    QString version;       // Normalized 3-segment string without 'v', e.g. "2026.11.1"
    QString tagName;       // e.g. "v2026.11.1"
    QString publishedAt;   // ISO-8601 timestamp or date string
    QString downloadUrl;   // Direct asset URL
    QString sha256;        // Lowercase 64-char hex digest
    qint64 fileSize = 0;   // Expected byte length (0 if unspecified)
    QString releaseNotes;  // Markdown changelog body
    QString htmlUrl;       // Web release page URL

    bool isValid() const
    {
        return !version.isEmpty() && !downloadUrl.isEmpty();
    }
};

class AppUpdater : public QObject
{
    Q_OBJECT

public:
    enum class State
    {
        Idle,
        Checking,
        UpToDate,
        UpdateAvailable,
        Downloading,
        ReadyToInstall,
        Error,
    };
    Q_ENUM(State)

    enum class InstallResult
    {
        StartedAndShouldQuit,
        DevBuildProtected,
        Failed,
    };

    explicit AppUpdater(QObject *parent = nullptr);
    ~AppUpdater() override;

    State state() const { return m_state; }
    bool lastCheckWasSilent() const { return m_lastCheckSilent; }
    QString currentVersion() const;
    UpdateReleaseInfo releaseInfo() const { return m_releaseInfo; }
    QString downloadedFilePath() const { return m_downloadedFilePath; }
    QString errorMessage() const { return m_errorMessage; }
    qint64 bytesReceived() const { return m_bytesReceived; }
    qint64 bytesTotal() const { return m_bytesTotal; }
    int downloadPercent() const { return m_downloadPercent; }

    static QString repositoryUrl();
    static QString releasesPageUrl();
    static QVersionNumber normalizeVersion(const QString &raw);
    static QString formatDisplayVersion(const QString &raw);
    static bool isNewerVersion(const QString &remoteVersion, const QString &localVersion);
    static QString applyMirrorPrefix(const QString &mirrorPrefix, const QString &targetUrl);
    static bool parseLatestJson(const QByteArray &jsonBytes,
                                UpdateReleaseInfo *outInfo,
                                QString *errorOut = nullptr);
    static bool parseGitHubReleaseJson(const QByteArray &jsonBytes,
                                       UpdateReleaseInfo *outInfo,
                                       QString *errorOut = nullptr);
    static bool verifyPeAndSha256(const QString &filePath,
                                  const QString &expectedSha256,
                                  qint64 expectedSize,
                                  QString *actualSha256Out = nullptr,
                                  QString *errorOut = nullptr);

    void setLocalVersionOverride(const QString &version);

    void checkForUpdates(bool silent = false);
    void startDownload();
    void cancelDownload();
    InstallResult launchUpdateInstaller(QString *errorOut = nullptr);

signals:
    void stateChanged(AppUpdater::State state);
    void downloadProgressChanged(qint64 bytesReceived, qint64 bytesTotal, int percent);
    void updateDetected(const UpdateReleaseInfo &info);

private:
    enum class MetadataFormat
    {
        LatestJson,
        GitHubApi,
    };

    struct CheckEndpoint
    {
        QUrl url;
        MetadataFormat format = MetadataFormat::LatestJson;
        int timeoutMs = 6000;
    };

    QNetworkAccessManager *ensureNetworkManager();
    QString configuredMirrorPrefix() const;
    void setState(State nextState, const QString &error = QString());
    void tryNextCheckEndpoint();
    void handleCheckReplyFinished();
    void startDownloadFromUrl(const QUrl &url, bool allowMirrorFallback);
    void handleDownloadReadyRead();
    void handleDownloadFinished();
    void cleanupActiveReply();
    void cleanupPartFile();

    QNetworkAccessManager *m_network = nullptr;
    QNetworkReply *m_activeReply = nullptr;
    QTimer *m_requestTimer = nullptr;
    QFile *m_partFile = nullptr;
    QCryptographicHash m_downloadHasher{QCryptographicHash::Sha256};

    State m_state = State::Idle;
    bool m_lastCheckSilent = false;
    bool m_requestTimedOut = false;
    bool m_downloadCancelled = false;
    bool m_downloadAllowMirrorRetry = false;
    QString m_localVersionOverride;
    QVector<CheckEndpoint> m_checkQueue;
    int m_checkIndex = 0;

    UpdateReleaseInfo m_releaseInfo;
    QString m_partFilePath;
    QString m_downloadedFilePath;
    QString m_errorMessage;
    qint64 m_bytesReceived = 0;
    qint64 m_bytesTotal = 0;
    int m_downloadPercent = 0;
};

#endif // APPUPDATER_H

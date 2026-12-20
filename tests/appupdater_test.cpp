#include "appupdater.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (AppUpdater().currentVersion() != QStringLiteral(VECTOR_LINK_VERSION))
        return 100;
    // 1. Version normalization & display formatting
    if (AppUpdater::formatDisplayVersion("2026.11") != QStringLiteral("2026.11.0") ||
        AppUpdater::formatDisplayVersion("2026-11") != QStringLiteral("2026.11.0") ||
        AppUpdater::formatDisplayVersion("v2026.11.1") != QStringLiteral("2026.11.1") ||
        AppUpdater::formatDisplayVersion("Vector_Link-v2026.12.3") != QStringLiteral("2026.12.3") ||
        !AppUpdater::normalizeVersion("invalid").isNull()) {
        return 1;
    }

    // 2. Version ordering (including 2-segment vs 3-segment equality)
    if (AppUpdater::isNewerVersion("2026.11.0", "2026.11") ||
        AppUpdater::isNewerVersion("v2026.11.0", "2026-11") ||
        !AppUpdater::isNewerVersion("v2026.11.1", "2026.11") ||
        !AppUpdater::isNewerVersion("v2026.11.10", "v2026.11.9") ||
        AppUpdater::isNewerVersion("v2026.10.99", "v2026.11.0")) {
        return 2;
    }

    // 3. Mirror prefix application
    const QString ghUrl =
        QStringLiteral("https://github.com/VarlarMorghulis/Vector_Link/releases/latest/download/latest.json");
    const QString mirrored =
        AppUpdater::applyMirrorPrefix(QStringLiteral("https://gh-proxy.com"), ghUrl);
    if (mirrored != QStringLiteral("https://gh-proxy.com/") + ghUrl ||
        AppUpdater::applyMirrorPrefix(QStringLiteral("https://gh-proxy.com/"), mirrored) != mirrored ||
        AppUpdater::applyMirrorPrefix(QStringLiteral("https://gh-proxy.com/"),
                                      QStringLiteral("http://127.0.0.1:9000/latest.json")) !=
            QStringLiteral("http://127.0.0.1:9000/latest.json")) {
        return 3;
    }

    // 4. latest.json manifest parsing
    const QByteArray sampleManifest = R"({
        "version": "2026.11.2",
        "tag": "v2026.11.2",
        "published_at": "2026-11-27T14:00:00Z",
        "download_url": "https://github.com/VarlarMorghulis/Vector_Link/releases/download/v2026.11.2/Vector_Link.exe",
        "sha256": "0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef",
        "size": 1048576,
        "notes": "## Highlights\n- Online update"
    })";
    UpdateReleaseInfo info;
    QString err;
    if (!AppUpdater::parseLatestJson(sampleManifest, &info, &err) ||
        info.version != QStringLiteral("2026.11.2") ||
        info.sha256 != QStringLiteral("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef") ||
        info.fileSize != 1048576 ||
        !info.releaseNotes.contains(QStringLiteral("Online update"))) {
        return 4;
    }

    const QByteArray badShaManifest = R"({
        "version": "2026.11.2",
        "download_url": "https://github.com/VarlarMorghulis/Vector_Link/releases/download/v2026.11.2/Vector_Link.exe",
        "sha256": "not-a-valid-sha"
    })";
    if (AppUpdater::parseLatestJson(badShaManifest, &info, &err)) {
        return 5;
    }

    // 5. GitHub Releases REST API JSON parsing (digest field + markdown body fallback)
    const QByteArray ghApiWithDigest = R"({
        "tag_name": "v2026.11.3",
        "draft": false,
        "prerelease": false,
        "published_at": "2026-11-27T15:00:00Z",
        "html_url": "https://github.com/VarlarMorghulis/Vector_Link/releases/tag/v2026.11.3",
        "body": "### Changelog\n- Bug fixes",
        "assets": [
            {
                "name": "README.txt",
                "browser_download_url": "https://github.com/VarlarMorghulis/Vector_Link/releases/download/v2026.11.3/README.txt",
                "size": 120
            },
            {
                "name": "Vector_Link.exe",
                "browser_download_url": "https://github.com/VarlarMorghulis/Vector_Link/releases/download/v2026.11.3/Vector_Link.exe",
                "size": 28000000,
                "digest": "sha256:fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210"
            }
        ]
    })";
    UpdateReleaseInfo ghInfo;
    if (!AppUpdater::parseGitHubReleaseJson(ghApiWithDigest, &ghInfo, &err) ||
        ghInfo.version != QStringLiteral("2026.11.3") ||
        ghInfo.sha256 != QStringLiteral("fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210") ||
        ghInfo.fileSize != 28000000) {
        return 6;
    }

    const QByteArray ghApiBodySha = R"({
        "tag_name": "v2026.11.4",
        "draft": false,
        "body": "Release notes\nSHA-256: aaaaaaaa11111111bbbbbbbb22222222cccccccc33333333dddddddd44444444\n",
        "assets": [
            {
                "name": "Vector_Link.exe",
                "browser_download_url": "https://github.com/VarlarMorghulis/Vector_Link/releases/download/v2026.11.4/Vector_Link.exe",
                "size": 512000
            }
        ]
    })";
    if (!AppUpdater::parseGitHubReleaseJson(ghApiBodySha, &ghInfo, &err) ||
        ghInfo.sha256 != QStringLiteral("aaaaaaaa11111111bbbbbbbb22222222cccccccc33333333dddddddd44444444")) {
        return 7;
    }

    // 6. PE header + SHA-256 file verification
    QTemporaryDir tempDir;
    if (!tempDir.isValid()) {
        return 8;
    }
    QByteArray fakePePayload("MZ");
    fakePePayload.append(QByteArray(4096, '\x90'));
    const QString expectedHex =
        QString::fromLatin1(QCryptographicHash::hash(fakePePayload, QCryptographicHash::Sha256).toHex()).toLower();

    const QString peFilePath = QDir(tempDir.path()).filePath(QStringLiteral("test_pkg.exe"));
    {
        QFile f(peFilePath);
        if (!f.open(QIODevice::WriteOnly) || f.write(fakePePayload) != fakePePayload.size()) {
            return 9;
        }
    }

    QString actualHex;
    if (!AppUpdater::verifyPeAndSha256(peFilePath, expectedHex, fakePePayload.size(), &actualHex, &err) ||
        actualHex != expectedHex) {
        return 10;
    }
    // Reject wrong hash
    if (AppUpdater::verifyPeAndSha256(
            peFilePath,
            QStringLiteral("0000000000000000000000000000000000000000000000000000000000000000"),
            fakePePayload.size(),
            nullptr,
            &err)) {
        return 11;
    }
    // Reject empty hash
    if (AppUpdater::verifyPeAndSha256(peFilePath, QString(), fakePePayload.size(), nullptr, &err)) {
        return 12;
    }
    // Reject wrong size
    if (AppUpdater::verifyPeAndSha256(peFilePath, expectedHex, fakePePayload.size() + 8, nullptr, &err)) {
        return 13;
    }
    // Reject non-PE header
    const QString nonPePath = QDir(tempDir.path()).filePath(QStringLiteral("html_error.exe"));
    const QByteArray htmlPayload("<html>502 Bad Gateway</html>");
    const QString htmlSha =
        QString::fromLatin1(QCryptographicHash::hash(htmlPayload, QCryptographicHash::Sha256).toHex()).toLower();
    {
        QFile f(nonPePath);
        if (!f.open(QIODevice::WriteOnly) || f.write(htmlPayload) != htmlPayload.size()) {
            return 14;
        }
    }
    if (AppUpdater::verifyPeAndSha256(nonPePath, htmlSha, htmlPayload.size(), nullptr, &err)) {
        return 15;
    }

    // 7. End-to-end async HTTP check + streaming download + SHA-256 verification via QTcpServer
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0)) {
        return 16;
    }
    const quint16 port = server.serverPort();
    bool serveCorruptBinary = false;

    const QByteArray manifestLive = QStringLiteral(
        "{"
        "\"version\":\"2026.11.5\","
        "\"tag\":\"v2026.11.5\","
        "\"download_url\":\"http://127.0.0.1:%1/Vector_Link.exe\","
        "\"sha256\":\"%2\","
        "\"size\":%3,"
        "\"notes\":\"### Test Release\\n- Live mock download\""
        "}")
        .arg(port)
        .arg(expectedHex)
        .arg(fakePePayload.size())
        .toUtf8();

    QObject::connect(&server, &QTcpServer::newConnection, &server, [&]() {
        while (QTcpSocket *sock = server.nextPendingConnection()) {
            QObject::connect(sock, &QTcpSocket::readyRead, sock, [&, sock]() {
                const QByteArray reqData = sock->readAll();
                if (!reqData.contains("\r\n\r\n")) {
                    return;
                }
                const bool isManifest = reqData.startsWith("GET /latest.json");
                QByteArray body = isManifest ? manifestLive : fakePePayload;
                if (!isManifest && serveCorruptBinary) {
                    body[10] = char(body[10] ^ 0xFF);
                }
                const QByteArray contentType = isManifest
                                                   ? QByteArrayLiteral("application/json")
                                                   : QByteArrayLiteral("application/octet-stream");
                const QByteArray header =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Type: " + contentType + "\r\n"
                    "Content-Length: " + QByteArray::number(body.size()) + "\r\n"
                    "Connection: close\r\n\r\n";
                sock->write(header);
                sock->write(body);
                sock->flush();
                sock->disconnectFromHost();
            });
        }
    });

    qputenv("VECTOR_LINK_UPDATE_MANIFEST_URL",
            QStringLiteral("http://127.0.0.1:%1/latest.json").arg(port).toUtf8());
    qputenv("VECTOR_LINK_UPDATE_MIRROR", QByteArray(""));

    AppUpdater updater;
    updater.setLocalVersionOverride(QStringLiteral("2026.11.0"));

    auto waitUntilNotState = [&](AppUpdater::State busyState, int timeoutMs) {
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        QObject::connect(&updater, &AppUpdater::stateChanged, &loop, [&](AppUpdater::State s) {
            if (s != busyState) {
                loop.quit();
            }
        });
        timeout.start(timeoutMs);
        if (updater.state() == busyState) {
            loop.exec();
        }
    };

    updater.checkForUpdates(false);
    waitUntilNotState(AppUpdater::State::Checking, 4000);
    if (updater.state() != AppUpdater::State::UpdateAvailable ||
        updater.releaseInfo().version != QStringLiteral("2026.11.5")) {
        return 17;
    }

    // First verify tampered download is rejected by SHA-256 guard
    serveCorruptBinary = true;
    updater.startDownload();
    waitUntilNotState(AppUpdater::State::Downloading, 4000);
    if (updater.state() != AppUpdater::State::Error) {
        return 18;
    }

    // Now verify intact download transitions cleanly to ReadyToInstall
    serveCorruptBinary = false;
    updater.startDownload();
    waitUntilNotState(AppUpdater::State::Downloading, 4000);
    if (updater.state() != AppUpdater::State::ReadyToInstall ||
        !QFile::exists(updater.downloadedFilePath())) {
        return 19;
    }
    QFile::remove(updater.downloadedFilePath());

    return 0;
}

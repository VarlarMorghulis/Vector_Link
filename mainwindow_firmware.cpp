#include "mainwindow.h"
#include "styledmessagedialog.h"
#include "uiiconutils.h"
#include "firmwareupdater.h"

#include <QDir>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QListWidgetItem>
#include <QSaveFile>
#include <QSize>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
QWidget *MainWindow::createFirmwarePanel()
{
    auto *panel = new QWidget(m_workArea);
    panel->setObjectName("firmwarePanel");

    auto *root = new QVBoxLayout(panel);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    auto *body = new QFrame(panel);
    body->setObjectName("firmwareBody");
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(16, 16, 16, 16);
    bodyLayout->setSpacing(2);

    auto *progressRow = new QHBoxLayout;
    progressRow->setSpacing(10);
    m_firmwareLoadProgress = new FirmwareProgressBar(body);
    m_firmwareLoadProgress->setObjectName("firmwareLoadProgress");
    m_firmwareLoadProgress->setRange(0, 100);
    m_firmwareLoadProgress->setValue(0);
    m_firmwareLoadProgress->setTextVisible(true);
    m_firmwareLoadProgress->setFormat("Host Firmware Load Status");
    progressRow->addWidget(m_firmwareLoadProgress, 1, Qt::AlignVCenter);
    m_firmwareDownloadLatestButton = makeButton("Download Latest");
    m_firmwareDownloadLatestButton->setParent(body);
    m_firmwareDownloadLatestButton->setObjectName("firmwareSecondaryButton");
    progressRow->addWidget(m_firmwareDownloadLatestButton, 0, Qt::AlignVCenter);
    connect(m_firmwareDownloadLatestButton, &QPushButton::clicked, this, &MainWindow::importLatestFirmware);
    bodyLayout->addLayout(progressRow);

    auto *listBlock = new QWidget(body);
    listBlock->setObjectName("firmwareListBlock");
    auto *listLayout = new QVBoxLayout(listBlock);
    listLayout->setContentsMargins(0, 0, 0, 0);
    listLayout->setSpacing(0);

    auto *listTitle = new QLabel("Firmware", listBlock);
    listTitle->setObjectName("firmwareListTitle");
    listTitle->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
    listTitle->setFixedHeight(24);
    listLayout->addWidget(listTitle);

    m_firmwareList = new QListWidget(listBlock);
    m_firmwareList->setObjectName("firmwareList");
    listLayout->addWidget(m_firmwareList, 1);
    bodyLayout->addWidget(listBlock, 1);

    root->addWidget(body, 1);

    auto *statusRow = new QHBoxLayout;
    statusRow->setContentsMargins(0, 0, 0, 0);
    statusRow->setSpacing(8);
    m_firmwareUploadProgress = new FirmwareProgressBar(panel);
    m_firmwareUploadProgress->setObjectName("firmwareUploadProgress");
    m_firmwareUploadProgress->setRange(0, 100);
    m_firmwareUploadProgress->setValue(0);
    m_firmwareUploadProgress->setTextVisible(true);
    m_firmwareUploadProgress->setFormat("FW Upload Status");
    statusRow->addWidget(m_firmwareUploadProgress, 1, Qt::AlignVCenter);

    auto makeFirmwareIconButton = [panel](const QString &iconPath) {
        auto *button = new QPushButton(panel);
        button->setProperty("firmwareIconButton", true);
        button->setCursor(Qt::PointingHandCursor);
        button->setFlat(true);
        button->setIcon(UiIconUtils::icon(iconPath, QSize(18, 18), QSize(16, 16)));
        button->setIconSize(QSize(18, 18));
        button->setMinimumSize(30, 30);
        button->setMaximumSize(30, 30);
        return button;
    };

    m_firmwareUploadButton = makeFirmwareIconButton(":/download.png");
    m_firmwareCancelButton = makeFirmwareIconButton(":/cancel.png");
    m_firmwareUploadButton->setToolTip("将固件上传到下位机");
    m_firmwareCancelButton->setToolTip("停止上传进程");
    m_firmwareUploadButton->installEventFilter(this);
    m_firmwareCancelButton->installEventFilter(this);
    connect(m_firmwareUploadButton, &QPushButton::clicked, this, &MainWindow::uploadSelectedFirmware);
    connect(m_firmwareCancelButton, &QPushButton::clicked, this, &MainWindow::cancelFirmwareUpload);
    statusRow->addWidget(m_firmwareUploadButton, 0, Qt::AlignVCenter);
    statusRow->addWidget(m_firmwareCancelButton, 0, Qt::AlignVCenter);
    root->addLayout(statusRow);

    return panel;
}

void MainWindow::importLatestFirmware()
{
    constexpr const char *EmbeddedFirmwarePath = ":/firmwares/Vector Mini G431 2026-11.hex";
    constexpr const char *CachedFirmwareName = "Vector Mini G431 2026-11.hex";

    QFile embeddedFirmware(QString::fromUtf8(EmbeddedFirmwarePath));
    if (!embeddedFirmware.exists() || !embeddedFirmware.open(QIODevice::ReadOnly)) {
        if (m_firmwareLoadProgress) {
            m_firmwareLoadProgress->setValue(0);
            m_firmwareLoadProgress->setFormat("Built-in firmware missing");
        }
        StyledMessageDialog::warning(this, QStringLiteral("\u56fa\u4ef6\u8d44\u6e90\u7f3a\u5931"), QStringLiteral("\u672a\u627e\u5230\u5185\u7f6e\u56fa\u4ef6\u8d44\u6e90\u3002"));
        return;
    }
    if (m_firmwareLoadProgress) {
        m_firmwareLoadProgress->setValue(25);
        m_firmwareLoadProgress->setFormat("Reading built-in firmware");
    }
    const QByteArray firmwareData = embeddedFirmware.readAll();
    embeddedFirmware.close();
    if (m_firmwareLoadProgress) {
        m_firmwareLoadProgress->setValue(55);
        m_firmwareLoadProgress->setFormat("Preparing host cache");
    }

    QString cacheRoot = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (cacheRoot.isEmpty()) {
        cacheRoot = QDir::currentPath();
    }
    QDir cacheDir(cacheRoot);
    if (!cacheDir.exists("firmwares") && !cacheDir.mkpath("firmwares")) {
        if (m_firmwareLoadProgress) {
            m_firmwareLoadProgress->setValue(0);
            m_firmwareLoadProgress->setFormat("Cache create failed");
        }
        StyledMessageDialog::warning(this, QStringLiteral("\u56fa\u4ef6\u7f13\u5b58\u521b\u5efa\u5931\u8d25"), QStringLiteral("\u65e0\u6cd5\u521b\u5efa\u56fa\u4ef6\u7f13\u5b58\u76ee\u5f55\u3002"));
        return;
    }

    const QString destination = cacheDir.filePath(QStringLiteral("firmwares/") +
                                                  QString::fromUtf8(CachedFirmwareName));
    QFile oldFirmware(destination);
    if (oldFirmware.exists()) {
        oldFirmware.setPermissions(QFileDevice::ReadOwner |
                                   QFileDevice::WriteOwner |
                                   QFileDevice::ReadUser |
                                   QFileDevice::WriteUser);
        oldFirmware.remove();
    }

    QSaveFile firmwareFile(destination);
    if (!firmwareFile.open(QIODevice::WriteOnly) ||
        firmwareFile.write(firmwareData) != firmwareData.size() ||
        !firmwareFile.commit()) {
        if (m_firmwareLoadProgress) {
            m_firmwareLoadProgress->setValue(0);
            m_firmwareLoadProgress->setFormat("Host load failed");
        }
        StyledMessageDialog::warning(this, QStringLiteral("\u56fa\u4ef6\u7f13\u5b58\u5199\u5165\u5931\u8d25"), QStringLiteral("\u65e0\u6cd5\u5c06\u56fa\u4ef6\u5199\u5165\u4e0a\u4f4d\u673a\u7f13\u5b58\u3002"));
        return;
    }

    if (m_firmwareList) {
        m_firmwareList->clear();
        auto *item = new QListWidgetItem(QString::fromUtf8(CachedFirmwareName));
        item->setData(Qt::UserRole, destination);
        m_firmwareList->addItem(item);
        m_firmwareList->setCurrentRow(0);
    }
    if (m_firmwareLoadProgress) {
        m_firmwareLoadProgress->setValue(100);
        m_firmwareLoadProgress->setFormat("Host Load Done");
    }
}

void MainWindow::uploadSelectedFirmware()
{
    if (!m_firmwareList || !m_firmwareList->currentItem()) {
        StyledMessageDialog::information(this, QStringLiteral("\u8bf7\u5148\u52a0\u8f7d\u56fa\u4ef6"), QStringLiteral("\u8bf7\u5148\u70b9\u51fb\u201c\u4e0b\u8f7d\u6700\u65b0\u7248\u201d\u52a0\u8f7d\u56fa\u4ef6\u3002"));
        return;
    }
    if (!m_serial->isOpen()) {
        StyledMessageDialog::information(this, QStringLiteral("\u8bbe\u5907\u672a\u8fde\u63a5"), QStringLiteral("\u8bf7\u5148\u8fde\u63a5\u8bbe\u5907\u540e\u518d\u4e0a\u4f20\u56fa\u4ef6\u3002"));
        return;
    }

    const QString path = m_firmwareList->currentItem()->data(Qt::UserRole).toString();
    if (m_firmwareDownloadLatestButton) {
        m_firmwareDownloadLatestButton->setEnabled(false);
    }
    if (m_firmwareUploadButton) {
        m_firmwareUploadButton->setEnabled(false);
    }
    if (m_firmwareCancelButton) {
        m_firmwareCancelButton->setEnabled(true);
    }
    if (m_firmwareUploadProgress) {
        m_firmwareUploadProgress->setValue(0);
        m_firmwareUploadProgress->setFormat("Starting upload");
    }
    QString error;
    applyDeviceStatus(0, 0);
    resetCurrentSpeedSetpoints(false);
    m_firmwareUploadActive = true;
    m_expectedSerialClose = true;
    m_serialDisconnectWarningShown = false;
    if (m_statusPollTimer) {
        m_statusPollTimer->stop();
    }
    m_statusPollPending = false;
    if (m_connectButton) {
        m_connectButton->setEnabled(false);
    }
    m_suppressParamReadyRead = true;
    if (!m_firmwareUpdater->uploadHexFile(path, &error)) {
        m_suppressParamReadyRead = false;
        m_firmwareUploadActive = false;
        if (!m_serial->isOpen() || error.contains("disconnected", Qt::CaseInsensitive)) {
            if (m_serial->isOpen()) {
                m_serial->close();
            }
            applyDeviceStatus(0, 0);
            resetCurrentSpeedSetpoints(false);
            updateSerialState(false);
            refreshPorts();
        } else {
            updateSerialState(true);
            if (m_statusPollTimer) {
                m_statusPollTimer->start();
            }
        }
        QTimer::singleShot(0, this, [this]() {
            m_expectedSerialClose = false;
        });
        if (m_firmwareUploadProgress) {
            m_firmwareUploadProgress->setValue(0);
            m_firmwareUploadProgress->setFormat(error.isEmpty() ? "Upload failed" : error);
        }
        if (m_firmwareDownloadLatestButton) {
            m_firmwareDownloadLatestButton->setEnabled(true);
        }
        if (m_firmwareUploadButton) {
            m_firmwareUploadButton->setEnabled(true);
        }
        StyledMessageDialog::warning(this, QStringLiteral("\u56fa\u4ef6\u4e0a\u4f20\u5931\u8d25"), QStringLiteral("\u56fa\u4ef6\u4e0a\u4f20\u5931\u8d25\uff0c\u8bf7\u68c0\u67e5\u8bbe\u5907\u8fde\u63a5\u548c\u56fa\u4ef6\u6587\u4ef6\u540e\u91cd\u8bd5\u3002"));
        return;
    }
    m_suppressParamReadyRead = false;
    m_firmwareUploadActive = false;
    QTimer::singleShot(0, this, [this]() {
        m_expectedSerialClose = false;
    });

    updateSerialState(true);
    if (m_statusPollTimer) {
        m_statusPollTimer->start();
    }
    readDeviceStatus();
    if (m_firmwareUploadProgress) {
        m_firmwareUploadProgress->setValue(100);
        m_firmwareUploadProgress->setFormat("Upload done");
    }
    if (m_firmwareDownloadLatestButton) {
        m_firmwareDownloadLatestButton->setEnabled(true);
    }
    if (m_firmwareUploadButton) {
        m_firmwareUploadButton->setEnabled(true);
    }
}

void MainWindow::cancelFirmwareUpload()
{
    if (m_firmwareUpdater) {
        m_firmwareUpdater->cancel();
    }
    if (m_firmwareUploadProgress) {
        m_firmwareUploadProgress->setFormat("Upload cancelled");
    }
    if (m_firmwareDownloadLatestButton) {
        m_firmwareDownloadLatestButton->setEnabled(true);
    }
    if (m_firmwareUploadButton) {
        m_firmwareUploadButton->setEnabled(true);
    }
}

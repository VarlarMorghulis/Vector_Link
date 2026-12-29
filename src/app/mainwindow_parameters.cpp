#include "binarychoicebutton.h"
#include "mainwindow.h"
#include "channelwidgets.h"
#include "numericinput.h"
#include "styledmessagedialog.h"
#include "uiiconutils.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>
#include <QAbstractButton>
#include <QComboBox>
#include <QDoubleValidator>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace {
bool valuesEqual(double lhs, double rhs)
{
    if (std::isnan(lhs) || std::isnan(rhs)) {
        return false;
    }
    return std::fabs(lhs - rhs) <= 1e-6;
}


QRect effectiveDarkBounds(const QImage &image)
{
    int minX = image.width();
    int minY = image.height();
    int maxX = -1;
    int maxY = -1;
    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = line[x];
            if (qAlpha(pixel) < 24) {
                continue;
            }

            const int luminance = (qRed(pixel) + qGreen(pixel) + qBlue(pixel)) / 3;
            if (luminance > 96) {
                continue;
            }

            minX = qMin(minX, x);
            minY = qMin(minY, y);
            maxX = qMax(maxX, x);
            maxY = qMax(maxY, y);
        }
    }
    return maxX >= minX && maxY >= minY
               ? QRect(minX, minY, maxX - minX + 1, maxY - minY + 1)
               : QRect();
}

QPixmap makeBinaryChoicePixmap(const QString &iconPath, int targetContentHeight, const QSize &canvasSize)
{
    static QHash<QString, QPixmap> cache;
    const QString cacheKey = QStringLiteral("%1|%2|%3x%4")
                                 .arg(iconPath)
                                 .arg(targetContentHeight)
                                 .arg(canvasSize.width())
                                 .arg(canvasSize.height());
    const auto cached = cache.constFind(cacheKey);
    if (cached != cache.constEnd()) {
        return cached.value();
    }

    QImage source(iconPath);
    if (source.isNull()) {
        return QPixmap();
    }

    constexpr int DevicePixelRatio = 4;
    const QSize rasterSize(canvasSize.width() * DevicePixelRatio,
                           canvasSize.height() * DevicePixelRatio);
    const int rasterContentHeight = targetContentHeight * DevicePixelRatio;

    source = source.convertToFormat(QImage::Format_ARGB32);
    const QRect bounds = effectiveDarkBounds(source);
    if (bounds.isNull()) {
        QPixmap pixmap = QPixmap::fromImage(source.scaled(rasterSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        pixmap.setDevicePixelRatio(DevicePixelRatio);
        cache.insert(cacheKey, pixmap);
        return pixmap;
    }

    const QImage scaled = source.copy(bounds).scaledToHeight(rasterContentHeight, Qt::SmoothTransformation);
    QImage canvas(rasterSize, QImage::Format_ARGB32);
    canvas.fill(Qt::transparent);

    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(QPoint((canvas.width() - scaled.width()) / 2,
                             (canvas.height() - scaled.height()) / 2),
                      scaled);

    QPixmap pixmap = QPixmap::fromImage(canvas);
    pixmap.setDevicePixelRatio(DevicePixelRatio);
    cache.insert(cacheKey, pixmap);
    return pixmap;
}

}

void MainWindow::syncParameterUiValueByKey(const QString &key, double value)
{
    if (key.trimmed().isEmpty()) {
        return;
    }

    m_syncingParameterUi = true;
    const QString normalizedKey = key.trimmed();
    for (const auto &binding : std::as_const(m_parameterUiBindings)) {
        if (binding.key == normalizedKey && binding.writeUiValue) {
            binding.writeUiValue(value);
        }
    }
    m_syncingParameterUi = false;
}

void MainWindow::syncParameterFromDevice(quint16 paramId, const QString &syncKey)
{
    if (!m_device.isOpen()) {
        return;
    }

    float readValue = 0.0f;
    if (m_device.readParameterValue(paramId, &readValue)) {
        syncParameterUiValueByKey(syncKey, double(readValue));
    }
}

void MainWindow::syncCalibrationResultsForMode(int completedMode)
{
    ensureParameterPanelCreated();
    ensureDebugPanelsCreated();

    if (completedMode == 4) {
        // R / L / flux identification also rewrites the current-loop gains, so
        // the readback has to cover the motor model and the gains.
        syncParameterFromDevice(0x0100, QStringLiteral("pole pairs"));
        syncParameterFromDevice(0x0101, QStringLiteral("phase resistance"));
        syncParameterFromDevice(0x0102, QStringLiteral("d axis inductance"));
        syncParameterFromDevice(0x0103, QStringLiteral("q axis inductance"));
        syncParameterFromDevice(0x0104, QStringLiteral("flux"));
        syncParameterFromDevice(0x0124, QStringLiteral("id kp"));
        syncParameterFromDevice(0x0125, QStringLiteral("id ki"));
        syncParameterFromDevice(0x0126, QStringLiteral("iq kp"));
        syncParameterFromDevice(0x0127, QStringLiteral("iq ki"));
        syncParameterFromDevice(0x0128, QStringLiteral("current bandwidth"));
    } else if (completedMode == 5) {
        const ActiveEncoderTarget target = activeCalibrationEncoder();
        if (target == ActiveEncoderTarget::OnBoard) {
            syncParameterFromDevice(0x0108, QStringLiteral("On Board direction"));
            syncParameterFromDevice(0x0109, QStringLiteral("On Board offset"));
        } else if (target == ActiveEncoderTarget::External) {
            syncParameterFromDevice(0x010D, QStringLiteral("External direction"));
            syncParameterFromDevice(0x010E, QStringLiteral("External offset"));
        }
        syncParameterFromDevice(0x0156, QStringLiteral("anticogging map valid"));
    } else if (completedMode == 6) {
        syncParameterFromDevice(0x0156, QStringLiteral("anticogging map valid"));
    }
}

void MainWindow::setParameterActionButtonsEnabled(bool enabled)
{
    if (m_paramDefaultButton) {
        m_paramDefaultButton->setEnabled(enabled);
    }
    if (m_paramDownloadAllButton) {
        m_paramDownloadAllButton->setEnabled(enabled);
    }
    if (m_paramUploadAllButton) {
        m_paramUploadAllButton->setEnabled(enabled);
    }
}

void MainWindow::registerParameterUiBinding(const QString &key, QObject *owner, std::function<void(double)> writeUiValue,
                                            std::function<bool(double *)> readUiValue)
{
    if (key.trimmed().isEmpty() || owner == nullptr || !writeUiValue) {
        return;
    }

    ParameterUiBinding binding;
    binding.key = key.trimmed();
    binding.owner = owner;
    binding.writeUiValue = std::move(writeUiValue);
    binding.readUiValue = std::move(readUiValue);
    m_parameterUiBindings.append(binding);
}

bool MainWindow::readParameterUiValueByKey(const QString &key, double *value) const
{
    if (value == nullptr || key.trimmed().isEmpty()) {
        return false;
    }

    const QString normalizedKey = key.trimmed();
    for (const auto &binding : m_parameterUiBindings) {
        if (binding.key == normalizedKey && binding.readUiValue) {
            double current = 0.0;
            if (binding.readUiValue(&current) && std::isfinite(current)) {
                *value = current;
                return true;
            }
        }
    }
    return false;
}

MainWindow::ActiveEncoderTarget MainWindow::activeCalibrationEncoder() const
{
    double onBoardVal = 0.0;
    double externalVal = 1.0;
    const bool hasOnBoard = readParameterUiValueByKey(QStringLiteral("On Board encoder enable"), &onBoardVal);
    const bool hasExternal = readParameterUiValueByKey(QStringLiteral("External encoder enable"), &externalVal);
    if (hasOnBoard && onBoardVal >= 0.5) {
        return ActiveEncoderTarget::OnBoard;
    }
    if ((!hasExternal && !hasOnBoard) || (hasExternal && externalVal >= 0.5)) {
        return ActiveEncoderTarget::External;
    }
    return ActiveEncoderTarget::None;
}

bool MainWindow::checkAndHandleSensorlessMtpaConflict(const QString &changedKey,
                                                      double requestedValue,
                                                      QWidget *dialogParent)
{
    const QString normalized = changedKey.trimmed();
    const QString sensorlessKey = QStringLiteral("Sensorless enable");
    const QString mtpaKey = QStringLiteral("MTPA/Field Weakening enable");
    const QString anticogKey = QStringLiteral("Anticogging enable");
    if (requestedValue < 0.5 ||
        (normalized != sensorlessKey && normalized != mtpaKey && normalized != anticogKey)) {
        return false;
    }

    ensureParameterPanelCreated();
    if (normalized == mtpaKey || normalized == anticogKey) {
        double sensorlessVal = 0.0;
        if (!readParameterUiValueByKey(sensorlessKey, &sensorlessVal) || sensorlessVal < 0.5) {
            return false;
        }
        syncParameterUiValueByKey(normalized, 0.0);
        const QString label = (normalized == mtpaKey)
                                  ? QStringLiteral("MTPA/FW Enable")
                                  : QStringLiteral("Anticogging Enable");
        StyledMessageDialog::warning(
            dialogParent ? dialogParent : this,
            QStringLiteral("\u53c2\u6570\u51b2\u7a81"),
            QStringLiteral("%1 \u4e0e Sensorless Enable \u65e0\u6cd5\u540c\u65f6\u4f7f\u80fd\uff0c\u5df2\u5c06 %1 \u5f3a\u5236\u8bbe\u4e3a\u5931\u80fd\u72b6\u6001\u3002")
                .arg(label));
        return true;
    }

    double mtpaVal = 0.0;
    double anticogVal = 0.0;
    const bool mtpaOn = readParameterUiValueByKey(mtpaKey, &mtpaVal) && mtpaVal >= 0.5;
    const bool anticogOn = readParameterUiValueByKey(anticogKey, &anticogVal) && anticogVal >= 0.5;
    if (!mtpaOn && !anticogOn) {
        return false;
    }

    syncParameterUiValueByKey(sensorlessKey, 0.0);
    const QString conflictLabel = (mtpaOn && anticogOn)
                                      ? QStringLiteral("Anticogging Enable\u3001MTPA/FW Enable")
                                      : mtpaOn ? QStringLiteral("MTPA/FW Enable")
                                               : QStringLiteral("Anticogging Enable");
    StyledMessageDialog::warning(
        dialogParent ? dialogParent : this,
        QStringLiteral("\u53c2\u6570\u51b2\u7a81"),
        QStringLiteral("%1 \u4e0e Sensorless Enable \u65e0\u6cd5\u540c\u65f6\u4f7f\u80fd\uff0c\u5df2\u5c06 Sensorless Enable \u5f3a\u5236\u8bbe\u4e3a\u5931\u80fd\u72b6\u6001\u3002")
            .arg(conflictLabel));
    return true;
}

void MainWindow::enforceSensorlessMtpaExclusivityAfterLoad(QWidget *dialogParent)
{
    const QString sensorlessKey = QStringLiteral("Sensorless enable");
    const QString mtpaKey = QStringLiteral("MTPA/Field Weakening enable");
    const QString anticogKey = QStringLiteral("Anticogging enable");
    double sensorlessVal = 0.0;
    double mtpaVal = 0.0;
    double anticogVal = 0.0;
    if (!readParameterUiValueByKey(sensorlessKey, &sensorlessVal) || sensorlessVal < 0.5) {
        return;
    }
    const bool mtpaOn = readParameterUiValueByKey(mtpaKey, &mtpaVal) && mtpaVal >= 0.5;
    const bool anticogOn = readParameterUiValueByKey(anticogKey, &anticogVal) && anticogVal >= 0.5;
    if (!mtpaOn && !anticogOn) {
        return;
    }

    if (mtpaOn) {
        syncParameterUiValueByKey(mtpaKey, 0.0);
        if (m_device.isOpen() && !m_device.exchangeActive()) {
            m_device.sendParameterWrite(0x0122, 0.0f);
        }
    }
    if (anticogOn) {
        syncParameterUiValueByKey(anticogKey, 0.0);
        if (m_device.isOpen() && !m_device.exchangeActive()) {
            m_device.sendParameterWrite(0x0155, 0.0f);
        }
    }
    if (isVisible()) {
        const QString conflictLabel = (mtpaOn && anticogOn)
                                          ? QStringLiteral("Anticogging Enable\u3001MTPA/FW Enable")
                                          : mtpaOn ? QStringLiteral("MTPA/FW Enable")
                                                   : QStringLiteral("Anticogging Enable");
        StyledMessageDialog::warning(
            dialogParent ? dialogParent : this,
            QStringLiteral("\u53c2\u6570\u51b2\u7a81"),
            QStringLiteral("%1 \u4e0e Sensorless Enable \u65e0\u6cd5\u540c\u65f6\u4f7f\u80fd\uff0c\u5df2\u5c06 %1 \u5f3a\u5236\u8bbe\u4e3a\u5931\u80fd\u72b6\u6001\u3002")
                .arg(conflictLabel));
    }
}

void MainWindow::syncParameterUiValue(const QString &key, QObject *source, double value)
{
    if (m_syncingParameterUi || key.trimmed().isEmpty()) {
        return;
    }

    m_syncingParameterUi = true;
    const QString normalizedKey = key.trimmed();
    for (const auto &binding : std::as_const(m_parameterUiBindings)) {
        if (binding.key == normalizedKey && binding.owner != source && binding.writeUiValue) {
            binding.writeUiValue(value);
        }
    }
    m_syncingParameterUi = false;
}

void MainWindow::registerExtraDefault(quint16 paramId, const QString &key)
{
    // Capture the initialized editor before remembered values or device readback.
    // A shared field (e.g. Speed Kp) must be restored and saved only once.
    if (m_extraDefaults.contains(paramId) ||
        std::any_of(m_parameterBindings.cbegin(), m_parameterBindings.cend(),
                    [paramId](const ParameterBinding &b) { return b.paramId == paramId; }))
        return;

    double value;
    if (readParameterUiValueByKey(key, &value))
        m_extraDefaults.insert(paramId, {key, value});
}

void MainWindow::restoreDefaultParameters()
{
    ensureParameterPanelCreated();
    ensureDebugPanelsCreated();
    ensureAnalysisPanelCreated();
    resetCurrentSpeedSetpoints(false);

    for (const auto &binding : std::as_const(m_parameterBindings)) {
        if (binding.writable && binding.restoreDefault) {
            binding.restoreDefault();
        }
    }
    for (const auto &field : std::as_const(m_extraDefaults))
        syncParameterUiValueByKey(field.key, field.value);
    syncParameterUiValueByKey(QStringLiteral("analysis/axis_select"), 1.0);
    if (m_restoreDebugRange)
        m_restoreDebugRange();
    m_savedParameterValues.clear();
    m_defaultsPendingSave = true;
}

void MainWindow::downloadAllParameters()
{
    ensureParameterPanelCreated();

    if (!m_device.isOpen()) {
        StyledMessageDialog::warning(this, QString::fromUtf8("设备未连接"), QString::fromUtf8("请先连接设备后再更新参数。"));
        return;
    }

    setParameterActionButtonsEnabled(false);
    // Only an explicit restore followed by Save extends the normal parameter-page writes.
    // Never replay a nonzero reference or overwrite a subsequent edit with a stale default.
    QMap<quint16, float> defaults;
    if (m_defaultsPendingSave) {
        if (m_sweepRunning || !m_device.confirmIdle()) {
            setParameterActionButtonsEnabled(true);
            StyledMessageDialog::warning(this, QStringLiteral("无法保存默认参数"),
                                         QStringLiteral("请确认电机已失能、无故障且扫频已结束。"));
            return;
        }
        for (auto it = m_extraDefaults.cbegin(); it != m_extraDefaults.cend(); ++it) {
            double value;
            if (!readParameterUiValueByKey(it->key, &value)) {
                setParameterActionButtonsEnabled(true);
                StyledMessageDialog::warning(this, QStringLiteral("参数内容不完整"),
                                             QStringLiteral("请检查调试和分析页面的参数。"));
                return;
            }
            if (value == it->value)
                defaults.insert(it.key(), float(value));
        }
    }
    // Save buttons can be clicked while an editor still has focus. Validate the
    // entire batch before changing flags or sending the first parameter.
    QMap<quint16, float> pending;
    for (const auto &binding : std::as_const(m_parameterBindings)) {
        if (!binding.writable || !binding.readUiValue)
            continue;
        double value;
        if (!binding.readUiValue(&value)) {
            setParameterActionButtonsEnabled(true);
            StyledMessageDialog::warning(this, tr("参数无效"), tr("请检查各项参数的数值和允许范围。"));
            return;
        }
        pending.insert(binding.paramId, float(value));
    }
    {
        double sensorlessVal = 0.0;
        double mtpaVal = 0.0;
        double anticogVal = 0.0;
        readParameterUiValueByKey(QStringLiteral("Sensorless enable"), &sensorlessVal);
        readParameterUiValueByKey(QStringLiteral("MTPA/Field Weakening enable"), &mtpaVal);
        readParameterUiValueByKey(QStringLiteral("Anticogging enable"), &anticogVal);
        float confirmed = 0.0f;
        if (sensorlessVal < 0.5) {
            m_device.sendParameterWriteConfirmed(0x010F, 0.0f, &confirmed);
        }
        if (mtpaVal < 0.5) {
            m_device.sendParameterWriteConfirmed(0x0122, 0.0f, &confirmed);
        }
        if (anticogVal < 0.5) {
            m_device.sendParameterWriteConfirmed(0x0155, 0.0f, &confirmed);
        }
    }
    for (const auto &binding : std::as_const(m_parameterBindings)) {
        if (!binding.writable || !binding.readUiValue) {
            continue;
        }

        float confirmedValue = 0.0f;
        if (!m_device.sendParameterWriteConfirmed(binding.paramId, pending.value(binding.paramId), &confirmedValue)) {
            setParameterActionButtonsEnabled(true);
            StyledMessageDialog::warning(this, QString::fromUtf8("参数更新失败"), QString::fromUtf8("参数更新失败，请检查设备连接后重试。"));
            return;
        }

        if (binding.writeUiValue) {
            binding.writeUiValue(double(confirmedValue));
        }
    }

    for (auto it = defaults.cbegin(); it != defaults.cend(); ++it) {
        float confirmed = 0.0f;
        if (!m_device.sendParameterWriteConfirmed(it.key(), it.value(), &confirmed)
            || !qFuzzyCompare(confirmed, it.value())) {
            setParameterActionButtonsEnabled(true);
            StyledMessageDialog::warning(this, QStringLiteral("参数更新失败"),
                QStringLiteral("恢复 %1 失败，未保存到 Flash。").arg(m_extraDefaults.value(it.key()).key));
            return;
        }
        syncParameterUiValueByKey(m_extraDefaults.value(it.key()).key, confirmed);
    }

    if (!m_device.saveParametersToFlash()) {
        setParameterActionButtonsEnabled(true);
        StyledMessageDialog::warning(this, QString::fromUtf8("参数保存失败"), QString::fromUtf8("参数保存失败，请检查设备连接后重试。"));
        return;
    }

    m_defaultsPendingSave = false;
    syncParameterFromDevice(0x0124, QStringLiteral("id kp"));
    syncParameterFromDevice(0x0125, QStringLiteral("id ki"));
    syncParameterFromDevice(0x0126, QStringLiteral("iq kp"));
    syncParameterFromDevice(0x0127, QStringLiteral("iq ki"));

    setParameterActionButtonsEnabled(true);
    StyledMessageDialog::information(this, QString::fromUtf8("参数已保存"), QString::fromUtf8("参数已更新并保存。"));
}

void MainWindow::uploadAllParameters()
{
    if (!m_device.isOpen()) {
        StyledMessageDialog::warning(this, QString::fromUtf8("设备未连接"), QString::fromUtf8("请先连接设备后再读取参数。"));
        return;
    }

    if (!readDeviceParameters(false)) {
        StyledMessageDialog::warning(this, QStringLiteral("参数读取失败"), QStringLiteral("参数读取失败，请检查设备连接后重试。"));
        return;
    }
    if (!m_demo && m_serialConnectionEstablished)
        m_connectButton->setToolTip(tr("断开连接"));
    enforceSensorlessMtpaExclusivityAfterLoad(this);
    StyledMessageDialog::information(this, QStringLiteral("参数已读取"), QStringLiteral("已读取设备当前参数。"));
}

bool MainWindow::readDeviceParameters(bool onConnect)
{
    ensureParameterPanelCreated();
    ensureDebugPanelsCreated();
    if (onConnect)
        ensureAnalysisPanelCreated();

    setParameterActionButtonsEnabled(false);
    const auto generation = m_device.generation();
    QMap<quint16, float> values;
    auto read = [&](quint16 id) {
        if (values.contains(id))
            return true;
        // The USB port may open just before the application is ready after reboot.
        const int attempts = onConnect ? 2 : 1;
        for (int i = 0; i < attempts && m_device.available() && generation == m_device.generation(); ++i) {
            float value;
            if (m_device.readParameterValue(id, &value) && std::isfinite(value)) {
                values.insert(id, value);
                return true;
            }
        }
        qWarning() << "Parameter readback failed" << Qt::hex << id;
        return false;
    };

    // Stage a single connection's replies before updating shared editors.
    bool complete = true;
    for (const auto &binding : std::as_const(m_parameterBindings)) {
        if (binding.readable && binding.writeUiValue && !read(binding.paramId)) {
            complete = false;
            break;
        }
    }
    for (auto it = m_extraDefaults.cbegin(); complete && it != m_extraDefaults.cend(); ++it) {
        const auto id = it.key();
        // Manual upload includes the current loop. Never restore live commands on reconnect.
        if (!onConnect && (id < 0x0124 || id > 0x0128))
            continue;
        if (id == 0x0135 || id == 0x0129 || id == 0x012F)
            continue;
        complete = read(id);
    }
    if (complete) {
        for (const auto &binding : std::as_const(m_parameterBindings)) {
            if (binding.readable && binding.writeUiValue)
                binding.writeUiValue(values.value(binding.paramId));
        }
        for (auto it = m_extraDefaults.cbegin(); it != m_extraDefaults.cend(); ++it) {
            if (values.contains(it.key()))
                syncParameterUiValueByKey(it->key, values.value(it.key()));
        }
        float mapValid = 0.0f;
        if (m_device.available() && generation == m_device.generation() &&
            m_device.readParameterValue(0x0156, &mapValid) && std::isfinite(mapValid)) {
            syncParameterUiValueByKey(QStringLiteral("anticogging map valid"), mapValid);
        }
        m_defaultsPendingSave = false;
    }
    setParameterActionButtonsEnabled(true);
    return complete;
}

QWidget *MainWindow::createParameterPanel()
{
    m_parameterBindings.clear();

    struct NumericRow {
        QString name;
        QString unit;
        QString value;
        double minimum = 0.0;
        double maximum = 0.0;
        double step = 0.0;
        int decimals = 0;
        bool allowZero = false;
        int paramId = -1;
        QString comment;
        QString syncKey;
        bool editable = true;
    };
    constexpr int ParamControlWidth = 560;
    constexpr int ParamControlMinWidth = 140;
    constexpr int ParamActionGap = 4;
    constexpr int ParamActionButtonSize = 24;
    constexpr int ParamEditorWidth = ParamControlWidth + 2 * ParamActionGap + 2 * ParamActionButtonSize;
    constexpr int ParamEditorMinWidth = ParamControlMinWidth + 2 * ParamActionGap + 2 * ParamActionButtonSize;

    auto *panel = new QWidget(m_workArea);
    panel->setObjectName("parameterPanel");
    panel->setFocusPolicy(Qt::ClickFocus);

    auto *root = new QHBoxLayout(panel);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(8);

    auto *menuPanel = new QFrame(panel);
    menuPanel->setObjectName("parameterMenuPanel");
    menuPanel->setMinimumWidth(190);
    menuPanel->setMaximumWidth(240);

    auto *menuLayout = new QVBoxLayout(menuPanel);
    menuLayout->setContentsMargins(12, 0, 12, 12);
    menuLayout->setSpacing(8);

    const QStringList items = {
        "Motor",
        "Encoder",
        "Sensorless",
        "Calibration",
        "Current",
        "Voltage",
        "Speed",
        "Temperature",
        "CAN",
        "Advanced",
    };

    QList<QPushButton *> menuButtons;
    const QIcon menuIcon = UiIconUtils::icon(QStringLiteral(":/parameter_setting_green.png"),
                                             QSize(27, 21),
                                             QSize(21, 21),
                                             UiIconUtils::BoundsMode::Alpha,
                                             QColor(Qt::black));
    for (const auto &item : items) {
        auto *button = new QPushButton(QStringLiteral("    ") + item, menuPanel);
        button->setObjectName("parameterMenuItem");
        button->setCursor(Qt::PointingHandCursor);
        button->setMinimumHeight(56);
        button->setFlat(true);
        button->setIcon(menuIcon);
        button->setIconSize(QSize(27, 21));
        button->setProperty("active", menuButtons.isEmpty());
        menuLayout->addWidget(button);
        menuButtons.append(button);
    }

    menuLayout->addStretch();
    root->addWidget(menuPanel);

    auto *editorFrame = new QFrame(panel);
    editorFrame->setObjectName("parameterEditorFrame");
    editorFrame->setFrameShape(QFrame::NoFrame);
    editorFrame->setAttribute(Qt::WA_StyledBackground, true);
    editorFrame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    auto *editorFrameLayout = new QVBoxLayout(editorFrame);
    editorFrameLayout->setContentsMargins(2, 2, 2, 2);
    editorFrameLayout->setSpacing(0);

    auto *pages = new QStackedWidget(editorFrame);
    pages->setObjectName("parameterEditor");
    pages->setAttribute(Qt::WA_StyledBackground, true);
    pages->setFocusPolicy(Qt::ClickFocus);
    pages->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    editorFrameLayout->addWidget(pages);

    auto formatValue = [](double value, int decimals) {
        return QString::number(value, 'f', decimals);
    };

    auto rangeDescription = [formatValue](const NumericRow &spec) {
        const QString minimum = formatValue(spec.minimum, spec.decimals);
        const QString unit = spec.unit.isEmpty() ? QString() : QStringLiteral(" ") + spec.unit;
        if (!std::isfinite(spec.maximum))
            return QStringLiteral("≥ ") + minimum + unit;
        const QString maximum = formatValue(spec.maximum, spec.decimals);
        if (spec.allowZero) {
            return QStringLiteral("0 \u6216 ") + minimum + QStringLiteral(" - ") + maximum + unit;
        }
        return minimum + QStringLiteral(" - ") + maximum + unit;
    };

    auto makeUploadButton = [](QWidget *parent) {
        auto *button = new QPushButton(parent);
        button->setObjectName("paramUploadButton");
        button->setCursor(Qt::PointingHandCursor);
        button->setFlat(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setFixedSize(ParamActionButtonSize, ParamActionButtonSize);
        UiIconUtils::applyRowActionIcon(button, UiIconUtils::RowActionGlyph::Upload);
        button->setToolTip(QStringLiteral("\u8bfb\u53d6\u53c2\u6570"));
        return button;
    };

    auto makeExplainButton = [](QWidget *parent,
                                const QString &parameter,
                                const QString &comment,
                                const QString &allowedValues = {}) {
        auto *button = new QPushButton(parent);
        button->setObjectName("paramExplainButton");
        button->setCursor(Qt::PointingHandCursor);
        button->setFlat(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setFixedSize(ParamActionButtonSize, ParamActionButtonSize);
        UiIconUtils::applyRowActionIcon(button, UiIconUtils::RowActionGlyph::Explain);
        button->setToolTip(QStringLiteral("\u53c2\u6570\u8bf4\u660e"));
        QObject::connect(button, &QPushButton::clicked, button, [button, parameter, comment, allowedValues]() {
            QString detail = comment;
            if (!allowedValues.isEmpty()) {
                detail += QStringLiteral("\n\u5141\u8bb8\u53d6\u503c\uff1a") + allowedValues;
            }
            StyledMessageDialog::detail(button, parameter, detail);
        });
        return button;
    };

    auto makeBinaryChoiceEditor = [this, makeUploadButton, makeExplainButton](bool defaultEnabled,
                                                                              const QString &comment,
                                                                              const QString &parameter,
                                                                              const QString &syncKey,
                                                                              int paramId = -1,
                                                                              QWidget *parent = nullptr,
                                                                              bool editable = true) {
        auto *editor = new QWidget(parent);
        editor->setObjectName("paramBinaryChoiceEditor");
        editor->setProperty("gainParamId",paramId);
        editor->setFixedHeight(24);
        editor->setMinimumWidth(ParamEditorMinWidth);
        editor->setMaximumWidth(ParamEditorWidth);
        editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *layout = new QHBoxLayout(editor);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto *choicePanel = new QWidget(editor);
        choicePanel->setObjectName("paramBinaryChoicePanel");
        choicePanel->setFixedHeight(24);
        choicePanel->setMinimumWidth(ParamControlMinWidth);
        choicePanel->setMaximumWidth(ParamControlWidth);
        choicePanel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *choiceLayout = new QHBoxLayout(choicePanel);
        choiceLayout->setContentsMargins(0, 0, 6, 0);
        choiceLayout->setSpacing(0);

        auto makeChoiceButton = [choicePanel](const QString &tooltip) {
            auto *button = new BinaryChoiceButton(choicePanel);
            button->setToolTip(tooltip);
            return button;
        };
        auto makeDecorIcon = [choicePanel](const QString &iconPath) {
            auto *icon = new QLabel(choicePanel);
            icon->setObjectName("paramBinaryChoiceIcon");
            icon->setFixedSize(20, 20);
            icon->setAlignment(Qt::AlignCenter);
            icon->setPixmap(makeBinaryChoicePixmap(iconPath, 14, QSize(20, 20)));
            icon->setAttribute(Qt::WA_TransparentForMouseEvents, true);
            return icon;
        };

        auto *enableButton = makeChoiceButton(QStringLiteral("enable"));
        auto *disableButton = makeChoiceButton(QStringLiteral("disable"));
        auto *enableIcon = makeDecorIcon(QStringLiteral(":/debug_correct.png"));
        auto *disableIcon = makeDecorIcon(QStringLiteral(":/debug_wrong.png"));
        auto applyChoice = [enableButton, disableButton](double value) {
            const bool enabled = value >= 0.5;
            const QSignalBlocker blockEnable(enableButton);
            const QSignalBlocker blockDisable(disableButton);
            enableButton->setChecked(enabled);
            disableButton->setChecked(!enabled);
            enableButton->clearFocus();
            disableButton->clearFocus();
        };
        applyChoice(defaultEnabled ? 1.0 : 0.0);
        enableButton->setEnabled(editable);
        disableButton->setEnabled(editable);
        enableButton->setCursor(editable ? Qt::PointingHandCursor : Qt::ArrowCursor);
        disableButton->setCursor(editable ? Qt::PointingHandCursor : Qt::ArrowCursor);

        choiceLayout->addWidget(enableButton, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(6);
        choiceLayout->addWidget(enableIcon, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(230);
        choiceLayout->addWidget(disableButton, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(6);
        choiceLayout->addWidget(disableIcon, 0, Qt::AlignVCenter);
        choiceLayout->addStretch(1);

        registerParameterUiBinding(syncKey, editor, applyChoice, [enableButton](double *value) {
            *value = enableButton->isChecked() ? 1.0 : 0.0;
            return true;
        });
        auto commitChoice = [this, syncKey, editor, applyChoice, paramId, editable](double value) {
            if (!editable) {
                return;
            }
            if (checkAndHandleSensorlessMtpaConflict(syncKey, value, editor)) {
                return;
            }
            applyChoice(value);
            syncParameterUiValue(syncKey, editor, value);
            if (paramId >= 0) {
                m_device.sendParameterWrite(quint16(paramId), float(value));
            }
        };
        QObject::connect(enableButton, &QAbstractButton::clicked, editor, [commitChoice]() { commitChoice(1.0); });
        QObject::connect(disableButton, &QAbstractButton::clicked, editor, [commitChoice]() { commitChoice(0.0); });

        auto *uploadButton = makeUploadButton(editor);
        auto *explainButton = makeExplainButton(editor, parameter, comment, QStringLiteral("enable / disable"));
        if (paramId >= 0) {
            QObject::connect(uploadButton, &QPushButton::clicked, editor, [this, paramId, syncKey, editor, applyChoice]() {
                float value = 0.0f;
                if (m_device.readParameterValue(quint16(paramId), &value)) {
                    applyChoice(value);
                    syncParameterUiValue(syncKey, editor, value);
                    enforceSensorlessMtpaExclusivityAfterLoad(editor);
                }
            });
            ParameterBinding binding;
            binding.paramId = quint16(paramId);
            binding.writable = editable;
            binding.readable = true;
            binding.readUiValue = [enableButton](double *value) { if (!value) return false; *value = enableButton->isChecked() ? 1.0 : 0.0; return true; };
            binding.writeUiValue = [this, syncKey, editor, applyChoice](double value) { applyChoice(value); syncParameterUiValue(syncKey, editor, value); };
            binding.restoreDefault = [this, syncKey, editor, applyChoice, defaultEnabled]() { const double value = defaultEnabled ? 1.0 : 0.0; applyChoice(value); syncParameterUiValue(syncKey, editor, value); };
            m_parameterBindings.append(binding);
        }
        layout->addWidget(choicePanel, 1, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(uploadButton, 0, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(explainButton, 0, Qt::AlignVCenter);
        return editor;
    };

    auto makeNumericEditor = [this, formatValue, rangeDescription, makeUploadButton, makeExplainButton](const NumericRow &spec,
                                                                                      QWidget *parent = nullptr) {
        auto *editor = new QWidget(parent);
        editor->setObjectName("paramNumericEditor");
        editor->setFixedHeight(24);
        editor->setMinimumWidth(ParamEditorMinWidth);
        editor->setMaximumWidth(ParamEditorWidth);
        editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *layout = new QHBoxLayout(editor);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto *inputFrame = new QWidget(editor);
        inputFrame->setObjectName("paramInputFrame");
        inputFrame->setFixedHeight(24);
        inputFrame->setMinimumWidth(ParamControlMinWidth);
        inputFrame->setMaximumWidth(ParamControlWidth);
        inputFrame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto *inputLayout = new QHBoxLayout(inputFrame);
        inputLayout->setContentsMargins(6, 1, 2, 1);
        inputLayout->setSpacing(0);

        bool initialOk = false;
        const double initialValue = spec.value.toDouble(&initialOk);
        const QString initialText = initialOk ? formatValue(initialValue, spec.decimals) : spec.value;
        auto *input = new NumericInput::Editor(initialText, inputFrame);
        input->setObjectName("paramEditInput");
        input->setProperty("editable", spec.editable);
        input->setFrame(false);
        input->setFixedHeight(22);
        input->setTextMargins(0, 0, 0, 0);
        input->setReadOnly(!spec.editable);
        input->setFocusPolicy(spec.editable ? Qt::StrongFocus : Qt::NoFocus);
        input->setCursor(spec.editable ? Qt::IBeamCursor : Qt::ArrowCursor);
        auto *validator = new QDoubleValidator(input);
        validator->setDecimals(spec.decimals);
        validator->setNotation(QDoubleValidator::StandardNotation);
        input->setValidator(validator);

        auto resizeInputToText = [input]() {
            const QString sample = input->text().isEmpty() ? QStringLiteral("0") : input->text();
            const int minimumWidth = input->fontMetrics().horizontalAdvance(QStringLiteral("0")) + 8;
            const int width = input->fontMetrics().horizontalAdvance(sample) + 8;
            input->setFixedWidth(qBound(minimumWidth, width, 140));
        };
        QObject::connect(input, &QLineEdit::textChanged, input, [resizeInputToText]() { resizeInputToText(); });
        QObject::connect(input, &QLineEdit::returnPressed, input, [input]() { input->clearFocus(); });
        resizeInputToText();

        auto applyValueToUi = [input, spec, formatValue, resizeInputToText](double value) {
            const QSignalBlocker blocker(input);
            input->acceptText(std::isfinite(value) ? formatValue(value, spec.decimals) : QString());
            resizeInputToText();
            input->clearFocus();
        };
        auto readCurrentUiValue = [input, spec](double *value) {
            bool ok = false;
            const double parsed = input->text().toDouble(&ok);
            if (!value || !ok || !std::isfinite(float(parsed)) || !input->hasAcceptableInput())
                return false;
            if (!(spec.allowZero && parsed == 0.0)
                && (parsed < spec.minimum || parsed > spec.maximum))
                return false;
            *value = parsed;
            return true;
        };

        input->setProperty("gainParamId",spec.paramId);
        inputLayout->addWidget(input, 0, Qt::AlignVCenter);

        auto *unitLabel = new QLabel(spec.unit, inputFrame);
        unitLabel->setObjectName("paramInputUnit");
        unitLabel->setVisible(!spec.unit.isEmpty());
        inputLayout->addWidget(unitLabel, 0, Qt::AlignVCenter);
        NumericInput::bindClickFocus(input, unitLabel);
        inputLayout->addStretch(1);

        auto *buttonColumn = new QWidget(inputFrame);
        buttonColumn->setObjectName("paramStepButtons");
        buttonColumn->setFixedSize(20, 20);
        auto *buttonLayout = new QVBoxLayout(buttonColumn);
        buttonLayout->setContentsMargins(4, 0, 4, 0);
        buttonLayout->setSpacing(0);

        auto makeStepButton = [buttonColumn](const QString &text) {
            auto *button = new QPushButton(text, buttonColumn);
            button->setObjectName("paramStepButton");
            button->setCursor(Qt::PointingHandCursor);
            button->setFlat(true);
            button->setFocusPolicy(Qt::NoFocus);
            button->setFixedSize(12, 11);
            return button;
        };

        auto *upButton = makeStepButton(QString::fromUtf8("\xE2\x96\xB2"));
        auto *downButton = makeStepButton(QString::fromUtf8("\xE2\x96\xBC"));
        upButton->setEnabled(spec.editable);
        downButton->setEnabled(spec.editable);
        upButton->setCursor(spec.editable ? Qt::PointingHandCursor : Qt::ArrowCursor);
        downButton->setCursor(spec.editable ? Qt::PointingHandCursor : Qt::ArrowCursor);
        buttonLayout->addWidget(upButton);
        buttonLayout->addWidget(downButton);
        inputLayout->addWidget(buttonColumn, 0, Qt::AlignVCenter);

        auto normalizeAndCommit = [this, input, editor, spec, formatValue, rangeDescription, readCurrentUiValue]() {
            double value;
            if (!readCurrentUiValue(&value)) {
                input->restore();
                StyledMessageDialog::warning(input, QStringLiteral("参数超出范围"),
                    QStringLiteral("%1\n允许范围：%2\n已恢复上一次有效值。").arg(spec.name, rangeDescription(spec)));
                return;
            }

            bool previousOk = false;
            const double previous = input->lastValidText().toDouble(&previousOk);
            input->acceptText(formatValue(value, spec.decimals));
            const double normalized = input->text().toDouble();
            syncParameterUiValue(spec.syncKey, editor, normalized);
            if (spec.paramId >= 0 && (!previousOk || !valuesEqual(previous, normalized)))
                m_device.sendParameterWrite(quint16(spec.paramId), float(normalized));
        };
        QObject::connect(input, &QLineEdit::editingFinished, editor, normalizeAndCommit);

        auto *uploadButton = makeUploadButton(editor);
        auto *explainButton = makeExplainButton(editor, spec.name, spec.comment, rangeDescription(spec));
        registerParameterUiBinding(spec.syncKey, editor, applyValueToUi, readCurrentUiValue);
        if (spec.paramId >= 0) {
            QObject::connect(uploadButton, &QPushButton::clicked, editor,
                             [this, spec, editor, applyValueToUi]() {
                                 float readValue = 0.0f;
                                 if (!m_device.readParameterValue(quint16(spec.paramId), &readValue)) {
                                     return;
                                 }
                                 applyValueToUi(double(readValue));
                                 syncParameterUiValue(spec.syncKey, editor, double(readValue));
                             });

            ParameterBinding binding;
            binding.paramId = quint16(spec.paramId);
            binding.writable = spec.editable;
            binding.readable = true;
            binding.readUiValue = readCurrentUiValue;
            binding.writeUiValue = [this, spec, editor, applyValueToUi](double value) {
                applyValueToUi(value);
                syncParameterUiValue(spec.syncKey, editor, value);
            };
            binding.restoreDefault = [this, spec, editor, applyValueToUi, initialOk, initialValue]() {
                const double value = initialOk ? initialValue : std::numeric_limits<double>::quiet_NaN();
                applyValueToUi(value);
                if (initialOk) {
                    syncParameterUiValue(spec.syncKey, editor, value);
                }
            };
            m_parameterBindings.append(binding);
        }

        layout->addWidget(inputFrame, 1, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(uploadButton, 0, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(explainButton, 0, Qt::AlignVCenter);

        if (spec.editable && spec.step > 0.0) {
            auto adjustValue = [input, spec, formatValue, readCurrentUiValue](int direction) {
                double value;
                if (!readCurrentUiValue(&value))
                    return; // normalizeAndCommit will reject the unfinished edit.

                double next = value + direction * spec.step;
                if (spec.allowZero) {
                    if (next <= 0.0) {
                        next = 0.0;
                    } else if (next < spec.minimum) {
                        next = spec.minimum;
                    } else if (next > spec.maximum) {
                        next = spec.maximum;
                    }
                } else {
                    next = qBound(spec.minimum, next, spec.maximum);
                }
                input->setText(formatValue(next, spec.decimals));
            };

            QObject::connect(upButton, &QPushButton::clicked, editor, [adjustValue, normalizeAndCommit]() {
                adjustValue(1);
                normalizeAndCommit();
            });
            QObject::connect(downButton, &QPushButton::clicked, editor, [adjustValue, normalizeAndCommit]() {
                adjustValue(-1);
                normalizeAndCommit();
            });
        }

        return editor;
    };

    auto makeCombo = [this, makeUploadButton, makeExplainButton](const QStringList &items,
                                              int paramId = -1,
                                              const QList<double> &values = {},
                                              const QString &comment = {},
                                              const QString &parameter = {},
                                              const QString &syncKey = {},
                                              QWidget *parent = nullptr,
                                              bool editable = true,
                                              int defaultIndex = 0) {
        auto *editor = new QWidget(parent);
        editor->setObjectName("paramComboEditor");
        editor->setProperty("gainParamId",paramId);
        editor->setFixedHeight(24);
        editor->setMinimumWidth(ParamEditorMinWidth);
        editor->setMaximumWidth(ParamEditorWidth);
        editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *layout = new QHBoxLayout(editor);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto *combo = ChannelUi::combo("paramEditCombo", editor);
        combo->setProperty("editable", editable);
        combo->setFixedHeight(24);
        combo->setEnabled(editable);
        combo->setCursor(editable ? Qt::PointingHandCursor : Qt::ArrowCursor);
        combo->setMinimumWidth(ParamControlMinWidth);
        combo->setMaximumWidth(ParamControlWidth);
        combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        for (int index = 0; index < items.size(); ++index) {
            const double value = index < values.size() ? values.at(index) : double(index);
            combo->addItem(items.at(index), value);
        }
        if (combo->count() > 0) {
            combo->setCurrentIndex(qBound(0, defaultIndex, combo->count() - 1));
        }
        auto committedValue = std::make_shared<double>(
            combo->count() > 0 ? combo->currentData().toDouble() : std::numeric_limits<double>::quiet_NaN());
        const double defaultValue = *committedValue;
        auto applyComboValue = [combo, committedValue](double value) {
            for (int index = 0; index < combo->count(); ++index) {
                const double itemValue = combo->itemData(index).toDouble();
                if (valuesEqual(itemValue, value)) {
                    const QSignalBlocker blocker(combo);
                    combo->setCurrentIndex(index);
                    *committedValue = itemValue;
                    break;
                }
            }
            combo->clearFocus();
        };
        auto readComboValue = [combo](double *value) {
            if (value == nullptr || combo->currentIndex() < 0) {
                return false;
            }
            *value = combo->currentData().toDouble();
            return true;
        };
        if (editable && paramId >= 0) {
            QObject::connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), editor,
                             [this, combo, paramId, syncKey, editor, committedValue](int index) {
                                 if (index < 0) {
                                     return;
                                 }
                                 const double value = combo->itemData(index).toDouble();
                                 if (valuesEqual(*committedValue, value)) {
                                     syncParameterUiValue(syncKey, editor, value);
                                     return;
                                 }
                                 syncParameterUiValue(syncKey, editor, value);
                                 if (m_device.sendParameterWrite(quint16(paramId), float(value))) {
                                     *committedValue = value;
                                 }
                             });
        }
        auto *uploadButton = makeUploadButton(editor);
        auto *explainButton = makeExplainButton(editor, parameter, comment, items.join(QStringLiteral(" / ")));
        registerParameterUiBinding(syncKey, editor, applyComboValue, readComboValue);
        if (paramId >= 0) {
            QObject::connect(uploadButton, &QPushButton::clicked, editor,
                             [this, paramId, syncKey, editor, applyComboValue]() {
                                 float readValue = 0.0f;
                                 if (!m_device.readParameterValue(quint16(paramId), &readValue)) {
                                     return;
                                 }
                                 applyComboValue(double(readValue));
                                 syncParameterUiValue(syncKey, editor, double(readValue));
                             });

            ParameterBinding binding;
            binding.paramId = quint16(paramId);
            binding.writable = editable;
            binding.readable = true;
            binding.readUiValue = readComboValue;
            binding.writeUiValue = [this, syncKey, editor, applyComboValue](double value) {
                applyComboValue(value);
                syncParameterUiValue(syncKey, editor, value);
            };
            binding.restoreDefault = [this, syncKey, editor, applyComboValue, defaultValue]() {
                applyComboValue(defaultValue);
                syncParameterUiValue(syncKey, editor, defaultValue);
            };
            m_parameterBindings.append(binding);
        }

        layout->addWidget(combo, 1, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(uploadButton, 0, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(explainButton, 0, Qt::AlignVCenter);
        return editor;
    };

    auto makeFixedValue = [this, makeUploadButton, makeExplainButton](const QString &value,
                                                                      const QString &comment = {},
                                                                      const QString &parameter = {},
                                                                      int paramId = -1,
                                                                      QWidget *parent = nullptr) {
        auto *editor = new QWidget(parent);
        editor->setObjectName("paramFixedEditor");
        editor->setProperty("gainParamId",paramId);
        editor->setFixedHeight(24);
        editor->setMinimumWidth(ParamEditorMinWidth);
        editor->setMaximumWidth(ParamEditorWidth);
        editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *layout = new QHBoxLayout(editor);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto *label = new QLabel(value, editor);
        label->setObjectName("paramFixedValue");
        label->setProperty("editable", false);
        label->setFixedHeight(24);
        label->setMinimumWidth(ParamControlMinWidth);
        label->setMaximumWidth(ParamControlWidth);
        label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        label->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        auto *uploadButton = makeUploadButton(editor);
        auto *explainButton = makeExplainButton(editor, parameter, comment, value);
        if (paramId >= 0) {
            QObject::connect(uploadButton, &QPushButton::clicked, editor,
                             [this, label, value, paramId]() {
                                 float readValue = 0.0f;
                                 if (!m_device.readParameterValue(quint16(paramId), &readValue)) {
                                     return;
                                 }
                                 Q_UNUSED(readValue);
                                 label->setText(value);
                             });
        }

        layout->addWidget(label, 1, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(uploadButton, 0, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(explainButton, 0, Qt::AlignVCenter);
        return editor;
    };

    auto makeEditorPage = [makeNumericEditor, pages](const QList<NumericRow> &rows, int baseParamId) {
        auto *editor = new QWidget(pages);
        editor->setObjectName("parameterEditorPage");
        editor->setAttribute(Qt::WA_StyledBackground, true);
        editor->setFocusPolicy(Qt::ClickFocus);
        auto *editorLayout = new QGridLayout(editor);
        editorLayout->setContentsMargins(18, 22, 18, 22);
        editorLayout->setHorizontalSpacing(10);
        editorLayout->setVerticalSpacing(6);

        for (int row = 0; row < rows.size(); ++row) {
            auto *name = new QLabel(rows.at(row).name, editor);
            name->setObjectName("paramEditLabel");
            name->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);

            NumericRow rowSpec = rows.at(row);
            if (baseParamId >= 0) rowSpec.paramId = baseParamId + row;
            editorLayout->addWidget(name, row, 0, Qt::AlignVCenter);
            editorLayout->addWidget(makeNumericEditor(rowSpec, editor), row, 1, Qt::AlignVCenter);
        }

        editorLayout->setColumnMinimumWidth(0, 70);
        editorLayout->setColumnStretch(1, 1);
        editorLayout->setRowStretch(rows.size(), 1);
        return editor;
    };

    auto rangedRow = [](const QString &name,
                        const QString &unit,
                        const QString &value,
                        double minimum,
                        double maximum,
                        double step,
                        int decimals,
                        bool allowZero,
                        const QString &comment) {
        NumericRow row;
        row.name = name;
        row.unit = unit;
        row.value = value;
        row.minimum = minimum;
        row.maximum = maximum;
        row.step = step;
        row.decimals = decimals;
        row.allowZero = allowZero;
        row.comment = comment;
        row.syncKey = name.toLower();
        return row;
    };

    constexpr double noUpperLimit = std::numeric_limits<double>::infinity();
    pages->addWidget(makeEditorPage({
        rangedRow("Pole Pairs", "", "7", 2.0, 21.0, 1.0, 0, false, QStringLiteral("电机极对数")),
        rangedRow("Phase Resistance", "mΩ", "0", 0, noUpperLimit, 0, 1, false, QStringLiteral("电机相电阻")),
        rangedRow("D Axis Inductance", "μH", "0", 0, noUpperLimit, 0, 1, false, QStringLiteral("电机d轴电感")),
        rangedRow("Q Axis Inductance", "μH", "0", 0, noUpperLimit, 0, 1, false, QStringLiteral("电机q轴电感")),
        rangedRow("Flux", "mWb", "0", 0, noUpperLimit, 0, 2, false, QStringLiteral("电机永磁体磁链")),
    }, 0x0100));

    auto makeEncoderGroup = [&](const QString &title, bool onBoard, QWidget *parent) {
        auto *section = new QWidget(parent);
        section->setObjectName("parameterGroupSection");
        section->setFocusPolicy(Qt::ClickFocus);
        auto *sectionLayout = new QVBoxLayout(section);
        sectionLayout->setContentsMargins(0, 0, 0, 0);
        sectionLayout->setSpacing(2);

        auto *titleLabel = new QLabel(title, section);
        titleLabel->setObjectName("parameterGroupTitle");
        titleLabel->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
        titleLabel->setFixedHeight(20);
        sectionLayout->addWidget(titleLabel);

        auto *group = new QFrame(section);
        group->setObjectName("parameterGroupBox");
        group->setFocusPolicy(Qt::ClickFocus);

        auto *groupLayout = new QVBoxLayout(group);
        groupLayout->setContentsMargins(16, 10, 16, 12);
        groupLayout->setSpacing(0);

        auto *grid = new QGridLayout;
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(6);

        auto addLabel = [grid, group](const QString &text, int row) {
            auto *label = new QLabel(text, group);
            label->setObjectName("paramEditLabel");
            label->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
            grid->addWidget(label, row, 0, Qt::AlignVCenter);
        };

        addLabel("Encoder Enable", 0);
        grid->addWidget(makeBinaryChoiceEditor(!onBoard,
                                               onBoard ? QStringLiteral("板载编码器使能") : QStringLiteral("外置编码器使能"),
                                               QStringLiteral("Encoder Enable"),
                                               onBoard ? QStringLiteral("On Board encoder enable") : QStringLiteral("External encoder enable"),
                                               onBoard ? 0x0105 : 0x010A,
                                               group),
                        0,
                        1,
                        Qt::AlignVCenter);

        addLabel("Type", 1);
        if (onBoard) {
            grid->addWidget(makeFixedValue("TLE5012B 15bit", QStringLiteral("板载编码器型号"), QStringLiteral("Type"), 0x0106, group), 1, 1, Qt::AlignVCenter);
        } else {
            grid->addWidget(makeCombo({"TLE5012B 15bit", "MT6816 14bit", "MT6701 14bit"},
                                      0x010B,
                                      {0.0, 1.0, 2.0},
                                      QStringLiteral("外置编码器型号"),
                                      QStringLiteral("Type"),
                                      QStringLiteral("External type"),
                                      group),
                            1,
                            1,
                            Qt::AlignVCenter);
        }

        addLabel("SPI Baudrate", 2);
        grid->addWidget(makeCombo({"10.63 Mbps", "5.31 Mbps", "2.66 Mbps"},
                                  onBoard ? 0x0107 : 0x010C,
                                  {0.0, 1.0, 2.0},
                                  onBoard ? QStringLiteral("板载编码器SPI波特率") : QStringLiteral("外置编码器SPI波特率"),
                                  QStringLiteral("SPI Baudrate"),
                                  onBoard ? QStringLiteral("On Board SPI Baudrate") : QStringLiteral("External SPI Baudrate"),
                                  group,
                                  true,
                                  1),
                        2, 1, Qt::AlignVCenter);

        addLabel("Direction", 3);
        grid->addWidget(makeCombo({"1", "-1"},
                                  onBoard ? 0x0108 : 0x010D,
                                  {1.0, -1.0},
                                  onBoard ? QStringLiteral("板载编码器方向") : QStringLiteral("外置编码器方向"),
                                  QStringLiteral("Direction"),
                                  onBoard ? QStringLiteral("On Board direction") : QStringLiteral("External direction"),
                                  group),
                        3,
                        1,
                        Qt::AlignVCenter);

        addLabel("Offset", 4);
        NumericRow offsetRow = rangedRow("Offset", "", "0", -32768, 32768, 0, 0, false,
                                         onBoard ? QStringLiteral("板载编码器偏移") : QStringLiteral("外置编码器偏移"));
        offsetRow.paramId = onBoard ? 0x0109 : 0x010E;
        offsetRow.syncKey = onBoard ? QStringLiteral("On Board offset") : QStringLiteral("External offset");
        grid->addWidget(makeNumericEditor(offsetRow, group), 4, 1, Qt::AlignVCenter);

        grid->setColumnStretch(1, 1);
        groupLayout->addLayout(grid);
        sectionLayout->addWidget(group);
        return section;
    };

    auto *encoderEditor = new QWidget(pages);
    encoderEditor->setObjectName("parameterEditorPage");
    encoderEditor->setAttribute(Qt::WA_StyledBackground, true);
    encoderEditor->setFocusPolicy(Qt::ClickFocus);
    auto *encoderLayout = new QVBoxLayout(encoderEditor);
    encoderLayout->setContentsMargins(12, 22, 12, 22);
    encoderLayout->setSpacing(16);
    encoderLayout->addWidget(makeEncoderGroup("On Board", true, encoderEditor));
    encoderLayout->addWidget(makeEncoderGroup("External", false, encoderEditor));
    encoderLayout->addStretch(1);
    pages->addWidget(encoderEditor);

    auto *sensorlessEditor = new QWidget(pages);
    sensorlessEditor->setObjectName("parameterEditorPage");
    sensorlessEditor->setAttribute(Qt::WA_StyledBackground, true);
    sensorlessEditor->setFocusPolicy(Qt::ClickFocus);
    auto *sensorlessLayout = new QGridLayout(sensorlessEditor);
    sensorlessLayout->setContentsMargins(18, 22, 18, 22);
    sensorlessLayout->setHorizontalSpacing(10);
    sensorlessLayout->setVerticalSpacing(6);

    auto addSensorlessLabel = [sensorlessLayout, sensorlessEditor](const QString &text, int row) {
        auto *label = new QLabel(text, sensorlessEditor);
        label->setObjectName("paramEditLabel");
        label->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        sensorlessLayout->addWidget(label, row, 0, Qt::AlignVCenter);
    };

    addSensorlessLabel(QStringLiteral("Sensorless Enable"), 0);
    sensorlessLayout->addWidget(makeBinaryChoiceEditor(false,
                                                      QStringLiteral("无感控制使能"),
                                                      QStringLiteral("Sensorless Enable"),
                                                      QStringLiteral("Sensorless enable"),
                                                      0x010F,
                                                      sensorlessEditor),
                                0, 1, Qt::AlignVCenter);

    // IF Speed crosses the wire as mechanical Turns/s, the same convention as
    // the other speed parameters; the firmware converts it to its internal
    // electrical rad/s with 2*pi*pole_pairs. The three times are seconds on both
    // sides, so the host applies no conversion to any of them.
    NumericRow ifSpeedRow = rangedRow("IF Speed", "Turns/s", "10", 0.5, 30.0, 0.5, 1, false,
                                      QStringLiteral("磁链观测器切入速度"));
    ifSpeedRow.paramId = 0x013D;
    addSensorlessLabel(ifSpeedRow.name, 1);
    sensorlessLayout->addWidget(makeNumericEditor(ifSpeedRow, sensorlessEditor), 1, 1, Qt::AlignVCenter);

    NumericRow ifLockRow = rangedRow("IF Lock Time", "s", "0.05", 0.01, 0.1, 0.01, 2, false,
                                     QStringLiteral("零速对齐保持时间"));
    ifLockRow.paramId = 0x013E;
    addSensorlessLabel(ifLockRow.name, 2);
    sensorlessLayout->addWidget(makeNumericEditor(ifLockRow, sensorlessEditor), 2, 1, Qt::AlignVCenter);

    NumericRow ifRampRow = rangedRow("IF Ramp Time", "s", "0.5", 0.01, 10.0, 0.1, 2, false,
                                     QStringLiteral("升速斜坡时间"));
    ifRampRow.paramId = 0x013F;
    addSensorlessLabel(ifRampRow.name, 3);
    sensorlessLayout->addWidget(makeNumericEditor(ifRampRow, sensorlessEditor), 3, 1, Qt::AlignVCenter);

    NumericRow ifRedragRow = rangedRow("IF Redrag Hyst", "s", "0.1", 0.01, 0.5, 0.01, 2, false,
                                       QStringLiteral("重拖迟滞时间"));
    ifRedragRow.paramId = 0x0143;
    addSensorlessLabel(ifRedragRow.name, 4);
    sensorlessLayout->addWidget(makeNumericEditor(ifRedragRow, sensorlessEditor), 4, 1, Qt::AlignVCenter);

    sensorlessLayout->setColumnStretch(1, 1);
    sensorlessLayout->setRowStretch(5, 1);
    pages->addWidget(sensorlessEditor);

    pages->addWidget(makeEditorPage({
        rangedRow("Calib Current", "A", "5", 1.0, 30.0, 1.0, 1, false, QStringLiteral("辨识和校准电流。抗齿槽校准直接以此值作为速度环电流上限")),
        rangedRow("Max Phase Resistance", "mΩ", "500", 200.0, 5000.0, 10.0, 1, false, QStringLiteral("最大相电阻容限")),
        rangedRow("Max Phase Inductance", "μH", "2000", 1000.0, 10000.0, 0.1, 1, false, QStringLiteral("最大相电感容限")),
        rangedRow("Max Calib Duty", "", "0.30", 0.1, 0.5, 0.01, 2, false, QStringLiteral("磁链校准中IF强拖最大占空比")),
    }, 0x0110));

    pages->addWidget(makeEditorPage({
        rangedRow("Current Output Limit", "A", "5", 0.1, 40.0, 0.0, 2, false, QStringLiteral("限制电流设定值及速度、位置模式的速度环输出，不用于抗齿槽校准")),
        rangedRow("Max Phase Current", "A", "10", 5.0, 75.0, 1.0, 1, false, QStringLiteral("最大相电流容限")),
    }, 0x0117));
    pages->addWidget(makeEditorPage({
        rangedRow("Min DC Input", "V", "13", 10.0, 16.0, 0.1, 1, false, QStringLiteral("最小母线电压容限")),
        rangedRow("Max DC Input", "V", "45", 40.0, 50.0, 0.1, 1, false, QStringLiteral("最大母线电压容限")),
    }, 0x0119));
    pages->addWidget(makeEditorPage({
        rangedRow("Speed Output Limit", "Turns/s", "10", 0.0, 400.0, 1.0, 1, false, QStringLiteral("限制速度设定值和位置环输出")),
        rangedRow("Max Speed", "Turns/s", "200", 10.0, 400.0, 1.0, 1, false, QStringLiteral("最大转速容限")),
    }, 0x011B));
    pages->addWidget(makeEditorPage({
        rangedRow("Max Temperature", "℃", "90", 60.0, 120.0, 1.0, 1, false, QStringLiteral("最大温度容限")),
    }, 0x011D));

    auto *canEditor = new QWidget(pages);
    canEditor->setObjectName("parameterEditorPage");
    canEditor->setAttribute(Qt::WA_StyledBackground, true);
    canEditor->setFocusPolicy(Qt::ClickFocus);
    auto *canLayout = new QGridLayout(canEditor);
    canLayout->setContentsMargins(28, 22, 28, 22);
    canLayout->setHorizontalSpacing(10);
    canLayout->setVerticalSpacing(6);

    auto *nodeIdLabel = new QLabel("Node ID", canEditor);
    nodeIdLabel->setObjectName("paramEditLabel");
    nodeIdLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    canLayout->addWidget(nodeIdLabel, 0, 0, Qt::AlignVCenter);
    NumericRow nodeIdRow = rangedRow("Node ID", "", "0", 0.0, 7.0, 1.0, 0, false, QStringLiteral("CAN节点ID"));
    nodeIdRow.paramId = 0x011E;
    canLayout->addWidget(makeNumericEditor(nodeIdRow, canEditor), 0, 1, Qt::AlignVCenter);

    auto *baudLabel = new QLabel("Baudrate", canEditor);
    baudLabel->setObjectName("paramEditLabel");
    baudLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    canLayout->addWidget(baudLabel, 1, 0, Qt::AlignVCenter);
    canLayout->addWidget(makeCombo({"100kbps", "125kbps", "200kbps", "250kbps", "500kbps", "1000kbps", "2000kbps", "2500kbps", "5000kbps"},
                                   0x011F,
                                   {100.0, 125.0, 200.0, 250.0, 500.0, 1000.0, 2000.0, 2500.0, 5000.0},
                                   QStringLiteral("CAN波特率"),
                                   QStringLiteral("Baudrate"),
                                   QStringLiteral("Baudrate"),
                                   canEditor,
                                   true,
                                   5),
                         1, 1, Qt::AlignVCenter);

    auto *timeoutLabel = new QLabel("Timeout", canEditor);
    timeoutLabel->setObjectName("paramEditLabel");
    timeoutLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    canLayout->addWidget(timeoutLabel, 2, 0, Qt::AlignVCenter);
    NumericRow timeoutRow = rangedRow("Timeout", "ms", "0", 50.0, 1000.0, 1.0, 0, true, QStringLiteral("CAN通信超时保护时间"));
    timeoutRow.paramId = 0x0120;
    canLayout->addWidget(makeNumericEditor(timeoutRow, canEditor), 2, 1, Qt::AlignVCenter);

    canLayout->setColumnStretch(1, 1);
    canLayout->setRowStretch(3, 1);
    pages->addWidget(canEditor);

    auto *advancedEditor = new QWidget(pages);
    advancedEditor->setObjectName("parameterEditorPage");
    advancedEditor->setAttribute(Qt::WA_StyledBackground, true);
    advancedEditor->setFocusPolicy(Qt::ClickFocus);
    auto *advancedLayout = new QVBoxLayout(advancedEditor);
    advancedLayout->setContentsMargins(12, 22, 12, 22);
    advancedLayout->setSpacing(16);

    auto *topGrid = new QGridLayout;
    topGrid->setContentsMargins(17, 0, 17, 0);
    topGrid->setHorizontalSpacing(10);
    topGrid->setVerticalSpacing(6);
    {
        auto *name = new QLabel(QStringLiteral("DQ Decoupling Enable"), advancedEditor);
        name->setObjectName("paramEditLabel");
        name->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        topGrid->addWidget(name, 0, 0, Qt::AlignVCenter);
        topGrid->addWidget(makeBinaryChoiceEditor(false,
                                                  QStringLiteral("dq轴前馈解耦使能"),
                                                  QStringLiteral("DQ Decoupling Enable"),
                                                  QStringLiteral("DQ decoupling enable"),
                                                  0x0121,
                                                  advancedEditor),
                           0, 1, Qt::AlignVCenter);
    }
    {
        auto *name = new QLabel(QStringLiteral("Anticogging Enable"), advancedEditor);
        name->setObjectName("paramEditLabel");
        name->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        topGrid->addWidget(name, 1, 0, Qt::AlignVCenter);
        topGrid->addWidget(makeBinaryChoiceEditor(false,
                                                  QStringLiteral("有感控制下启用抗齿槽转矩补偿。请先完成 Anticogging Calibration，确认 Map Valid 为 valid。"),
                                                  QStringLiteral("Anticogging Enable"),
                                                  QStringLiteral("Anticogging enable"),
                                                  0x0155,
                                                  advancedEditor),
                           1, 1, Qt::AlignVCenter);
    }
    topGrid->setColumnStretch(1, 1);
    advancedLayout->addLayout(topGrid);

    auto *mtpaSection = new QWidget(advancedEditor);
    mtpaSection->setObjectName("parameterGroupSection");
    mtpaSection->setFocusPolicy(Qt::ClickFocus);
    auto *mtpaSectionLayout = new QVBoxLayout(mtpaSection);
    mtpaSectionLayout->setContentsMargins(0, 0, 0, 0);
    mtpaSectionLayout->setSpacing(2);

    auto *mtpaTitle = new QLabel(QStringLiteral("MTPA/FW"), mtpaSection);
    mtpaTitle->setObjectName("parameterGroupTitle");
    mtpaTitle->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
    mtpaTitle->setFixedHeight(20);
    mtpaSectionLayout->addWidget(mtpaTitle);

    auto *mtpaGroup = new QFrame(mtpaSection);
    mtpaGroup->setObjectName("parameterGroupBox");
    mtpaGroup->setFocusPolicy(Qt::ClickFocus);

    auto *mtpaGroupLayout = new QVBoxLayout(mtpaGroup);
    mtpaGroupLayout->setContentsMargins(16, 10, 16, 12);
    mtpaGroupLayout->setSpacing(0);

    auto *mtpaGrid = new QGridLayout;
    mtpaGrid->setContentsMargins(0, 0, 0, 0);
    mtpaGrid->setHorizontalSpacing(10);
    mtpaGrid->setVerticalSpacing(6);

    auto addMtpaLabel = [mtpaGrid, mtpaGroup](const QString &text, int row) {
        auto *label = new QLabel(text, mtpaGroup);
        label->setObjectName("paramEditLabel");
        label->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        mtpaGrid->addWidget(label, row, 0, Qt::AlignVCenter);
    };

    addMtpaLabel(QStringLiteral("MTPA/Field Weakening Enable"), 0);
    mtpaGrid->addWidget(makeBinaryChoiceEditor(false,
                                               QStringLiteral("MTPA/弱磁控制使能"),
                                               QStringLiteral("MTPA/Field Weakening Enable"),
                                               QStringLiteral("MTPA/Field Weakening enable"),
                                               0x0122,
                                               mtpaGroup),
                        0, 1, Qt::AlignVCenter);

    NumericRow fwMaxCurrentRow = rangedRow("FW Max Current", "A", "5", 0.0, 40.0, 0.5, 1, false,
                                           QStringLiteral("最大弱磁电流（设0则仅启用MTPA不弱磁）"));
    fwMaxCurrentRow.paramId = 0x0152;
    addMtpaLabel(fwMaxCurrentRow.name, 1);
    mtpaGrid->addWidget(makeNumericEditor(fwMaxCurrentRow, mtpaGroup), 1, 1, Qt::AlignVCenter);

    NumericRow fwMarginRow = rangedRow("FW Voltage Margin", "", "0.90", 0.80, 0.93, 0.01, 2, false,
                                       QStringLiteral("弱磁电压利用率阈值"));
    fwMarginRow.paramId = 0x0136;
    addMtpaLabel(fwMarginRow.name, 2);
    mtpaGrid->addWidget(makeNumericEditor(fwMarginRow, mtpaGroup), 2, 1, Qt::AlignVCenter);

    NumericRow fwBwRow = rangedRow("FW Bandwidth", "rad/s", "20", 1.0, 100.0, 1.0, 1, false,
                                   QStringLiteral("弱磁电压环响应带宽"));
    fwBwRow.paramId = 0x0138;
    addMtpaLabel(fwBwRow.name, 3);
    mtpaGrid->addWidget(makeNumericEditor(fwBwRow, mtpaGroup), 3, 1, Qt::AlignVCenter);

    mtpaGrid->setColumnStretch(1, 1);
    mtpaGroupLayout->addLayout(mtpaGrid);
    mtpaSectionLayout->addWidget(mtpaGroup);
    advancedLayout->addWidget(mtpaSection);
    advancedLayout->addStretch(1);
    pages->addWidget(advancedEditor);

    auto updateMenuState = [menuButtons](QPushButton *activeButton) {
        for (auto *button : menuButtons) {
            button->setProperty("active", button == activeButton);
            button->style()->unpolish(button);
            button->style()->polish(button);
        }
    };

    for (int index = 0; index < menuButtons.size(); ++index) {
        connect(menuButtons.at(index), &QPushButton::clicked, pages, [pages, menuButtons, updateMenuState, index]() {
            pages->setCurrentIndex(index);
            updateMenuState(menuButtons.at(index));
        });
    }

    root->addWidget(editorFrame, 3);

    return panel;
}

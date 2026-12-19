#pragma once
#include <QColor>
#include <QWidget>

class QComboBox;
class QMenu;
class QPushButton;
class QDialog;

namespace ChannelUi
{
QMenu *menu(QWidget *parent, bool root);
void styleEditor(QDialog &dialog);
QComboBox *combo(const QString &name, QWidget *parent = nullptr);
void addGroup(QComboBox *box, const QString &title);
void addVariable(
    QComboBox *box, const QString &label, const QString &token, const QColor &color, const QString &unit);

class ColorPicker final : public QWidget
{
public:
    explicit ColorPicker(const QColor &initial);

    QColor color() const { return m_color; }

private:
    void select(const QColor &color);
    QColor m_color;
    QPushButton *m_custom = nullptr;
};
} // namespace ChannelUi

#pragma once

#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QSignalBlocker>

namespace NumericInput {
class Editor : public QLineEdit
{
public:
    Editor(const QString &text, QWidget *parent) : QLineEdit(text, parent), m_lastValid(text) {}

    void acceptText(const QString &text)
    {
        m_lastValid = text;
        setText(text);
    }
    void restore()
    {
        setText(m_lastValid);
        // Leaving a rejected edit must not commit the restored text.
        const QSignalBlocker blocker(this);
        clearFocus();
    }
    const QString &lastValidText() const { return m_lastValid; }

protected:
    // Qt skips editingFinished for intermediate text such as an empty field or "-".
    void focusOutEvent(QFocusEvent *event) override
    {
        if (!isReadOnly() && !hasAcceptableInput()) {
            setText(m_lastValid);
            const QSignalBlocker blocker(this);
            QLineEdit::focusOutEvent(event);
            return;
        }
        QLineEdit::focusOutEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
            && !isReadOnly() && !hasAcceptableInput()) {
            restore();
            return;
        }
        QLineEdit::keyPressEvent(event);
    }

private:
    QString m_lastValid;
};

inline void bindClickFocus(QLineEdit *input, QLabel *unit)
{
    if (input->isReadOnly())
        return;

    // The line edit is only as wide as its digits. Keep its tab policy intact
    // by setting the frame's click policy before assigning the focus proxy.
    auto *frame = input->parentWidget();
    frame->setFocusPolicy(Qt::ClickFocus);
    frame->setFocusProxy(input);
    unit->setFocusProxy(input);
}
}

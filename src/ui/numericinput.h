#pragma once

#include <QLabel>
#include <QLineEdit>

namespace NumericInput {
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

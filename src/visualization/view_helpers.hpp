#pragma once

#include "core/compression.hpp"

#include <QFontDatabase>
#include <QLabel>
#include <QPlainTextEdit>
#include <QString>

namespace marc::visualization {

inline QString hexByte(Byte byte)
{
    return QStringLiteral("%1").arg(byte, 2, 16, QLatin1Char('0')).toUpper();
}

inline QString byteName(Byte byte)
{
    if (byte == ' ') {
        return QStringLiteral("20  Space");
    }
    if (byte == '\n') {
        return QStringLiteral("0A  LF");
    }
    if (byte == '\r') {
        return QStringLiteral("0D  CR");
    }
    if (byte == '\t') {
        return QStringLiteral("09  Tab");
    }
    if (byte >= 33 && byte <= 126) {
        return QStringLiteral("%1  %2").arg(hexByte(byte), QChar(byte));
    }
    return hexByte(byte);
}

inline QString bitText(ByteView bits)
{
    QString text;
    for (auto bit : bits) {
        text += QChar(bit == 0 ? '0' : '1');
    }
    return text;
}

inline QPlainTextEdit* textOutput(const QString& label, const QString& name)
{
    auto* output = new QPlainTextEdit;
    output->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    output->setAccessibleName(label);
    output->setObjectName(name);
    output->setReadOnly(true);
    output->setTabChangesFocus(true);
    return output;
}

inline QLabel* plainLabel(const QString& text = {})
{
    auto* label = new QLabel(text);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

} // namespace marc::visualization

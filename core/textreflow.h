/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef OKULAR_TEXTREFLOW_H
#define OKULAR_TEXTREFLOW_H

#include "okularcore_export.h"
#include <QSet>
#include <QString>

namespace Okular
{
// Evidence consists of intact spellings, never guesses from other line breaks.
struct OKULARCORE_EXPORT TextReflowContext {
    QSet<QString> words;
    QSet<QString> compounds;
    void addText(const QString &text);
};

OKULARCORE_EXPORT bool hasLineEndHyphen(const QString &text);
OKULARCORE_EXPORT QString removeLineBreaks(const QString &text, const TextReflowContext &context, bool forceJoinHyphens = false);
}
#endif

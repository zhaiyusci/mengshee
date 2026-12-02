/*
    SPDX-FileCopyrightText: 2005 Piotr Szymanski <niedakh@gmail.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "core/misc.h"
#include "core/textreflow.h"

#include <QDebug>
#include <QFile>
#include <QRegularExpression>
#include <QSet>

#include "debug_p.h"

using namespace Okular;

class TextSelection::Private
{
public:
    int direction;
    NormalizedPoint cur[2];
};

TextSelection::TextSelection(const NormalizedPoint &start, const NormalizedPoint &end)
    : d(std::make_unique<Private>())
{
    if (end.y - start.y < 0 || (end.y - start.y == 0 && end.x - start.x < 0)) {
        d->direction = 1;
    } else {
        d->direction = 0;
    }

    d->cur[0] = start;
    d->cur[1] = end;
}

TextSelection::~TextSelection() = default;

NormalizedPoint TextSelection::start() const
{
    return d->cur[d->direction % 2];
}

NormalizedPoint TextSelection::end() const
{
    return d->cur[(d->direction + 1) % 2];
}

namespace
{
QString normalizedLineBreaks(QString text)
{
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    text.replace(QChar(0x2028), QLatin1Char('\n'));
    text.replace(QChar(0x2029), QStringLiteral("\n\n"));
    return text;
}

bool dictionaryContains(const QString &word)
{
    // Exact whole-word lookup: OS spell checkers may silently check the two
    // halves of an unknown hyphenated spelling as independent words.
    static const QSet<QByteArray> words = [] {
        QSet<QByteArray> result;
        QFile file(QStringLiteral(":/text-reflow/english-words.txt"));
        if (file.open(QIODevice::ReadOnly)) {
            for (const auto &line : file.readAll().split('\n')) {
                const QByteArray word = line.trimmed();
                if (!word.isEmpty())
                    result.insert(word);
            }
        }
        return result;
    }();
    return words.contains(word.toLatin1());
}
}

void Okular::TextReflowContext::addText(const QString &text)
{
    static const QRegularExpression words(QStringLiteral(R"(\b\p{L}+\b)"), QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression compounds(QStringLiteral(R"(\b\p{L}+[-\x{2010}]\p{L}+\b)"), QRegularExpression::UseUnicodePropertiesOption);
    auto matches = words.globalMatch(text);
    while (matches.hasNext())
        this->words.insert(matches.next().captured().toCaseFolded());
    matches = compounds.globalMatch(text);
    while (matches.hasNext())
        this->compounds.insert(matches.next().captured().toCaseFolded().replace(QChar(0x2010), QLatin1Char('-')));
}

bool Okular::hasLineEndHyphen(const QString &text)
{
    static const QRegularExpression boundary(QStringLiteral(R"([A-Za-z][-\x{2010}][ \t]*\n[ \t]*[A-Za-z])"));
    return boundary.match(normalizedLineBreaks(text)).hasMatch();
}

QString Okular::removeLineBreaks(const QString &text)
{
    TextReflowContext context;
    context.addText(text);
    return removeLineBreaks(text, context);
}

QString Okular::removeLineBreaks(const QString &text, const TextReflowContext &context, bool forceJoinHyphens)
{
    if (text.isEmpty())
        return text;
    const QString normalized = normalizedLineBreaks(text);
    static const QRegularExpression horizontal(QStringLiteral("[ \t]+"));
    static const QRegularExpression endWord(QStringLiteral(R"((?<![\p{L}\p{N}'-])([A-Za-z]+)[-\x{2010}]$)"));
    static const QRegularExpression startWord(QStringLiteral(R"(^([A-Za-z]+)(?![\p{L}\p{N}'-]))"));
    const auto cjk = [](QChar c) {
        const ushort u = c.unicode();
        return (u >= 0x2e80 && u <= 0x9fff) || (u >= 0xac00 && u <= 0xd7af) || (u >= 0xf900 && u <= 0xfaff) || (u >= 0xff01 && u <= 0xff60);
    };
    QString result;
    bool paragraph = false;
    for (QString line : normalized.split(QLatin1Char('\n'))) {
        line = line.trimmed();
        line.replace(horizontal, QStringLiteral(" "));
        if (line.isEmpty()) {
            if (!result.isEmpty())
                paragraph = true;
            continue;
        }
        if (!result.isEmpty()) {
            if (paragraph) {
                result += QStringLiteral("\n\n");
            } else if (result.endsWith(QChar(0x00ad))) {
                result.chop(1); // Explicit discretionary hyphen, not punctuation.
            } else if (result.endsWith(QLatin1Char('-')) || result.endsWith(QChar(0x2010)) || result.endsWith(QChar(0x2011))) {
                const auto left = endWord.match(result);
                const auto right = startWord.match(line);
                if (left.hasMatch() && right.hasMatch()) {
                    const QString joined = QString(left.captured(1) + right.captured(1)).toCaseFolded();
                    const QString compound = QString(left.captured(1) + QLatin1Char('-') + right.captured(1)).toCaseFolded();
                    if (forceJoinHyphens || (!context.compounds.contains(compound) && !dictionaryContains(compound) && (context.words.contains(joined) || dictionaryContains(joined)))) {
                        result.chop(1);
                    }
                }
                // Otherwise join at the preserved hyphen, without inserting a space.
            } else if (!(cjk(result.back()) && cjk(line.front()))) {
                result += QLatin1Char(' ');
            }
        }
        result += line;
        paragraph = false;
    }
    result.remove(QChar(0x00ad));
    return result;
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef OKULAR_TEXTCOPY_H
#define OKULAR_TEXTCOPY_H

#include <QString>
class QWidget;
namespace Okular
{
class Document;
}

// Returns false on cancellation/document replacement; clipboard stays untouched.
bool copyReflowedText(Okular::Document *document, const QString &text, bool forceJoinHyphens, QWidget *owner, bool copySelection = false);
#endif

/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "latexbackend.h"
#include "latex/mathjaxbackend.h"
#include "latex/stemtexbackend.h"

namespace GuiUtils
{
std::unique_ptr<LatexBackend> createDefaultLatexBackend()
{
    if (mathJaxSelected()) {
        return std::make_unique<MathJaxBackend>();
    }
    return std::make_unique<StemTeXBackend>();
}
}

// SPDX-License-Identifier: GPL-2.0-or-later
"use strict";

const assert = require("node:assert/strict");
const {test} = require("node:test");

test("reopens inline and display formulas in editable paragraph structure", async () => {
    const {documentFromLatex} = await import("../latex-editor/latex-document.mjs");
    const raw = String.raw`质量 \textbf{为 $m$}。 % ignored`
        + "\n" + String.raw`\[\frac{1}{2}\]` + "\n" + String.raw`精度 90\%。`;
    const {version, value} = JSON.parse(documentFromLatex(raw));
    assert.equal(version, 1);
    assert.equal(value.length, 3);
    const [prose, display, last] = value;
    assert.equal(prose.children[0].text, "质量 ");
    assert.deepEqual(prose.children[1], {text: "为 ", bold: true});
    assert.equal(prose.children[2].texExpression, "m");
    assert.equal(prose.children[2].display, false);
    assert.deepEqual(prose.children[2].children, [{text: "", bold: true}]);
    assert.equal(display.children[1].texExpression, String.raw`\frac{1}{2}`);
    assert.equal(display.children[1].display, true);
    assert.deepEqual(last.children, [{text: "精度 90%。"}]);
});

test("keeps numbered AMS environments and handles escaped dollars", async () => {
    const {documentFromLatex} = await import("../latex-editor/latex-document.mjs");
    const environment = String.raw`\begin{equation}x=1\end{equation}`;
    const raw = String.raw`价格 \$10.` + "\n" + environment;
    const {value} = JSON.parse(documentFromLatex(raw));
    assert.equal(value[0].children.map(leaf => leaf.text).join(""), "价格 $10.");
    assert.equal(value[1].children[1].numbered, true);
});

test("imports the built-in LaTeX note and keeps prose logos editable", async () => {
    const {documentFromLatex} = await import("../latex-editor/latex-document.mjs");
    const builtIn = JSON.parse(documentFromLatex(String.raw`\LaTeX`));
    assert.equal(builtIn.value[0].children[1].texExpression, String.raw`\LaTeX`);
    assert.equal(builtIn.value[0].children[1].display, false);

    const {value} = JSON.parse(documentFromLatex(String.raw`使用 \textbf{\TeX{}} 和 \LaTeX  排版`));
    const children = value[0].children;
    assert.deepEqual(children.filter(node => node.type === "inline_equation").map(node => node.texExpression), [String.raw`\TeX`, String.raw`\LaTeX`]);
    assert.deepEqual(children[1].children, [{ text: "", bold: true }]);
    assert.equal(children.filter(node => node.text).map(node => node.text).join(""), "使用  和 排版");
});

test("keeps an unknown command and balanced arguments verbatim without losing later math", async () => {
    const {importLatexDocument} = await import("../latex-editor/latex-document.mjs");
    const unsupported = String.raw`\mycommand[option={\nested[2]{v}}]{内容 $y$ % 不删除注释`
        + "\nmore}";
    const result = importLatexDocument("前文 " + unsupported + " 继续 $x$。");
    const {value} = JSON.parse(result.document);
    const leaves = value.flatMap(paragraph => paragraph.children);
    assert.ok(result.warnings.some(warning => warning.includes("\\mycommand")));
    assert.equal(value.map(p => p.children.filter(node => node.mengsheeLatexLiteral).map(node => node.text).join("")).join("\n"), unsupported);
    assert.ok(leaves.filter(node => node.mengsheeLatexLiteral).every(node => node.code));
    assert.equal(leaves[0].text, "前文 ");
    assert.equal(leaves.at(-1).text, "。");
    assert.deepEqual(leaves.filter(node => node.type === "inline_equation").map(node => node.texExpression), ["x"]);
});

test("preserves malformed prose controls and continues parsing supported formulas", async () => {
    const {importLatexDocument} = await import("../latex-editor/latex-document.mjs");
    const result = importLatexDocument(String.raw`前文 \textbf{未闭合 $x 后续 \? 继续 \(y\)。`);
    const {value} = JSON.parse(result.document);
    const leaves = value[0].children;
    assert.deepEqual(leaves.filter(node => node.mengsheeLatexLiteral).map(node => node.text), [String.raw`\textbf{`, "$", String.raw`\?`]);
    assert.equal(leaves.find(node => node.type === "inline_equation").texExpression, "y");
    assert.equal(leaves.at(-1).text, "。");
    assert.ok(result.warnings.length >= 3);
});

test("keeps a standalone document's preamble and boundaries literal while rendering its body", async () => {
    const {importLatexDocument} = await import("../latex-editor/latex-document.mjs");
    const preamble = String.raw`% 原有注释` + "\n" + String.raw`\documentclass{article}\usepackage{amsmath}\begin{document}`;
    const result = importLatexDocument(preamble + "\n正文 $x$。\n" + String.raw`\end{document}`);
    const {value} = JSON.parse(result.document);
    const leaves = value.flatMap(paragraph => paragraph.children);
    assert.equal(leaves[0].text, "% 原有注释");
    assert.equal(leaves[1].text, String.raw`\documentclass{article}\usepackage{amsmath}\begin{document}`);
    assert.equal(leaves.at(-1).text, String.raw`\end{document}`);
    assert.ok(leaves[0].code && leaves[1].code && leaves.at(-1).code);
    assert.equal(leaves.find(node => node.type === "inline_equation").texExpression, "x");
    assert.ok(leaves.some(node => node.text === "正文 "));
    assert.ok(result.warnings.some(warning => warning.includes("完整 LaTeX 文档")));
});

test("scans double dollars and nested AMS math without confusing escaped or grouped delimiters", async () => {
    const {importLatexDocument} = await import("../latex-editor/latex-document.mjs");
    const aligned = String.raw`\begin{align*}\begin{aligned}u&=v\\w&=x\end{aligned}\end{align*}`;
    const formulaWithComment = String.raw`x + \text{\$5} % $ is part of the comment` + "\n" + " + y";
    const input = String.raw`\(z\) $$\frac{1}{2}$$` + "\n$" + formulaWithComment + "$\n" + aligned;
    const {document, warnings} = importLatexDocument(input);
    const formulas = JSON.parse(document).value.flatMap(paragraph => paragraph.children).filter(node => node.type === "inline_equation");
    assert.deepEqual(formulas.map(node => node.texExpression), ["z", String.raw`\frac{1}{2}`, formulaWithComment, aligned]);
    assert.deepEqual(formulas.map(node => node.display), [false, true, false, true]);
    assert.deepEqual(formulas.map(node => node.numbered), [false, false, false, false]);
    assert.deepEqual(warnings, []);
});

test("does not discover math or document boundaries inside comments or verbatim", async () => {
    const {importLatexDocument} = await import("../latex-editor/latex-document.mjs");
    const verbatim = String.raw`\begin{verbatim*}` + "\n" + String.raw`$hidden$ \end{document} {` + "\n" + String.raw`\end{verbatim*}`;
    const inlineVerb = String.raw`\verb|% $hidden$ \begin{document}|`;
    const input = inlineVerb + "\n" + verbatim + "\n" + String.raw`% $comment$` + "\n" + String.raw`\(visible\)`;
    const {document, warnings} = importLatexDocument(input);
    const leaves = JSON.parse(document).value.flatMap(paragraph => paragraph.children);
    assert.equal(leaves.filter(node => node.mengsheeLatexLiteral).map(node => node.text).join("\n"), inlineVerb + "\n" + verbatim);
    assert.deepEqual(leaves.filter(node => node.type === "inline_equation").map(node => node.texExpression), ["visible"]);
    assert.deepEqual(warnings, []);
});

test("an unclosed inline delimiter cannot consume the next paragraph's formula", async () => {
    const {importLatexDocument} = await import("../latex-editor/latex-document.mjs");
    const {document, warnings} = importLatexDocument("未闭合的 $x\n\n下一段 $y$。");
    const leaves = JSON.parse(document).value.flatMap(paragraph => paragraph.children);
    assert.deepEqual(leaves.filter(node => node.type === "inline_equation").map(node => node.texExpression), ["y"]);
    assert.equal(leaves.find(node => node.mengsheeLatexLiteral).text, "$");
    assert.equal(warnings.length, 1);
});

test("an unclosed brace in one formula does not consume the next formula", async () => {
    const {importLatexDocument} = await import("../latex-editor/latex-document.mjs");
    const {document} = importLatexDocument(String.raw`前文 $\frac{1}{$ 然后 $\frac{3}{4}$。`);
    const leaves = JSON.parse(document).value.flatMap(paragraph => paragraph.children);
    assert.deepEqual(leaves.filter(node => node.type === "inline_equation").map(node => node.texExpression), [
        String.raw`\frac{1}{`, String.raw`\frac{3}{4}`
    ]);
    assert.equal(leaves.some(node => node.text?.includes("然后")), true);
});

test("restores a tagged legacy fragment with the SDK's exact code spelling", async () => {
    const {restoreLiteralLatex} = await import("../latex-editor/latex-document.mjs");
    const raw = String.raw`\unknown{a_b#c%$~^}`;
    const encoded = String.raw`\texttt{\textbf{\textbackslash{}unknown\{a\_b\#c\%\$\textasciitilde{}\textasciicircum{}\}}}`;
    const rich = JSON.stringify({version: 1, value: [{type: "p", children: [
        {text: "new text"}, {text: raw, bold: true, code: true, mengsheeLatexLiteral: true}
    ]}]});
    const withFormula = `new text ${encoded} \\(${encoded}\\)`;
    assert.equal(restoreLiteralLatex(withFormula, rich), `new text ${raw} \\(${encoded}\\)`);
});

test("retains ordinary code and ambiguous spellings during legacy restoration", async () => {
    const {restoreLiteralLatex} = await import("../latex-editor/latex-document.mjs");
    const literal = {text: String.raw`\same`, code: true, mengsheeLatexLiteral: true};
    const ordinary = {text: literal.text, code: true};
    const rich = JSON.stringify({version: 1, value: [{type: "p", children: [ordinary, literal]}]});
    const encoded = String.raw`\texttt{\textbackslash{}same}`;
    const source = encoded + " and " + encoded;
    assert.equal(restoreLiteralLatex(source, rich), source);
    const onlyLiteral = JSON.stringify({version: 1, value: [{type: "p", children: [literal]}]});
    assert.equal(restoreLiteralLatex(source, onlyLiteral), source);
    assert.equal(restoreLiteralLatex(`\\emph{${encoded}}`, onlyLiteral), String.raw`\emph{\same}`);
});

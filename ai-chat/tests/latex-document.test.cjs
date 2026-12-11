// SPDX-License-Identifier: GPL-2.0-or-later
"use strict";

const assert = require("node:assert/strict");
const {test} = require("node:test");

// Stub the MathJax token positions so the tests exercise the source-to-editor
// conversion without depending on the optional Tormulaext runtime.
const matching = (...formulas) => ([input]) => formulas.map(({raw, math, display}) => {
    const start = input.indexOf(raw);
    assert.notEqual(start, -1);
    return {start: {n: start}, end: {n: start + raw.length}, math, display};
});

test("reopens inline and display formulas in editable paragraph structure", async () => {
    const {documentFromLatex} = await import("../latex-editor/latex-document.mjs");
    const raw = String.raw`质量 \textbf{为 $m$}。 % ignored`
        + "\n" + String.raw`\[\frac{1}{2}\]` + "\n" + String.raw`精度 90\%。`;
    const parser = matching(
        {raw: "$m$", math: "m", display: false},
        {raw: String.raw`\[\frac{1}{2}\]`, math: String.raw`\frac{1}{2}`, display: true}
    );
    const {version, value} = JSON.parse(documentFromLatex(raw, parser));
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
    const {value} = JSON.parse(documentFromLatex(raw, matching(
        {raw: String.raw`\$`, math: "$", display: null},
        {raw: environment, math: environment, display: true}
    )));
    assert.equal(value[0].children.map(leaf => leaf.text).join(""), "价格 $10.");
    assert.equal(value[1].children[1].numbered, true);
});

test("imports the built-in LaTeX note and keeps prose logos editable", async () => {
    const {documentFromLatex} = await import("../latex-editor/latex-document.mjs");
    const builtIn = JSON.parse(documentFromLatex(String.raw`\LaTeX`, matching()));
    assert.equal(builtIn.value[0].children[1].texExpression, String.raw`\LaTeX`);
    assert.equal(builtIn.value[0].children[1].display, false);

    const {value} = JSON.parse(documentFromLatex(String.raw`使用 \textbf{\TeX{}} 和 \LaTeX  排版`, matching()));
    const children = value[0].children;
    assert.deepEqual(children.filter(node => node.type === "inline_equation").map(node => node.texExpression), [String.raw`\TeX`, String.raw`\LaTeX`]);
    assert.deepEqual(children[1].children, [{ text: "", bold: true }]);
    assert.equal(children.filter(node => node.text).map(node => node.text).join(""), "使用  和 排版");
});

test("keeps an unknown command and balanced arguments verbatim without losing later math", async () => {
    const {importLatexDocument} = await import("../latex-editor/latex-document.mjs");
    const unsupported = String.raw`\mycommand[option={\nested[2]{v}}]{内容 $y$ % 不删除注释`
        + "\nmore}";
    const result = importLatexDocument("前文 " + unsupported + " 继续 $x$。", matching(
        {raw: "$y$", math: "y", display: false},
        {raw: "$x$", math: "x", display: false}
    ));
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
    const result = importLatexDocument(String.raw`前文 \textbf{未闭合 $x 后续 \? 继续 \(y\)。`, matching(
        {raw: String.raw`\(y\)`, math: "y", display: false}
    ));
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
    const result = importLatexDocument(preamble + "\n正文 $x$。\n" + String.raw`\end{document}`, matching(
        {raw: "$x$", math: "x", display: false}
    ));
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

// SPDX-License-Identifier: GPL-2.0-or-later

const commandMarks = new Map([
    ["textbf", "bold"], ["textit", "italic"], ["emph", "italic"],
    ["underline", "underline"], ["texttt", "code"],
    ["textsubscript", "subscript"], ["textsuperscript", "superscript"]
]);

function prepareSource(source) {
    if (typeof source !== "string" || source.length > 250000) {
        throw new Error("LaTeX 源码不能超过 250,000 个字符。");
    }
    // Mask comments at their original offsets: the finder should ignore them,
    // but a command displayed literally must retain its exact arguments.
    const original = source.replace(/\r\n?/g, "\n");
    const comments = new Map();
    const verbatim = new Map();
    const text = original.replace(/\\verb\*?([^a-zA-Z\s])[^\n]*?\1|\\[^\n]|%[^\n]*/gu, (token, delimiter, start) => {
        if (token.startsWith("%")) {
            comments.set(start, start + token.length);
            return " ".repeat(token.length);
        }
        if (delimiter !== undefined) verbatim.set(start, start + token.length);
        return token;
    });
    const documentBoundaries = new Map();
    let bodyStart = 0;
    let bodyEnd = text.length;
    for (const command of text.matchAll(/\\\\|\\(begin|end)\s*\{document\}/gu)) {
        if (command[1] === "begin" && !bodyStart) {
            bodyStart = command.index + command[0].length;
            documentBoundaries.set(0, bodyStart);
        } else if (command[1] === "end" && bodyStart) {
            bodyEnd = command.index;
            documentBoundaries.set(bodyEnd, bodyEnd + command[0].length);
            break;
        }
    }
    return {original, text, comments, verbatim, documentBoundaries, bodyStart, bodyEnd};
}

// Match braces separately from brackets so prose like \textbf{[draft}
// still has a valid formatting group. Brackets inside braces do not close
// optional arguments outside them.
function groupEnds(text, verbatim) {
    const ends = new Map();
    const braces = [];
    const brackets = [[]];
    for (let i = 0; i < text.length; i++) {
        const literalEnd = verbatim.get(i);
        if (literalEnd !== undefined) {
            i = literalEnd - 1;
        } else if (text[i] === "\\") {
            i++;
        } else if (text[i] === "{") {
            braces.push(i);
            brackets.push([]);
        } else if (text[i] === "}" && braces.length) {
            ends.set(braces.pop(), i + 1);
            brackets.pop();
        } else if (text[i] === "[") {
            brackets.at(-1).push(i);
        } else if (text[i] === "]" && brackets.at(-1).length) {
            ends.set(brackets.at(-1).pop(), i + 1);
        }
    }
    return ends;
}

function endOfLiteralCommand(text, ends, offset, limit) {
    while (offset < limit) {
        const start = offset;
        while (offset < limit && (text[offset] === " " || text[offset] === "\t")) offset++;
        if (offset >= limit || (text[offset] !== "{" && text[offset] !== "[")) {
            return start;
        }
        const end = ends.get(offset);
        // Don't hide the rest of the note behind an unclosed argument.
        if (end === undefined || end > limit) return offset + 1;
        offset = end;
    }
    return offset;
}

// The Plate model takes structured paragraph leaves. Decode the text forms
// emitted by its own LaTeX exporter when reopening an older source-only note.
function readProse(prepared, tokens, insert, insertFormula, warn) {
    const {original, text, comments, verbatim, documentBoundaries} = prepared;
    const ends = groupEnds(text, verbatim);
    let offset = 0;
    const controlWord = /[a-zA-Z]+/uy;
    function read(marks, depth, limit) {
        let pending = "";
        const flush = () => {
            if (pending) insert({text: pending, ...marks});
            pending = "";
        };
        const literal = (start, end, warning) => {
            flush();
            // Keep the source in the rich model. The ordinary editor exporter
            // may escape it as code so a different engine can typeset it safely.
            insert({text: original.slice(start, end), ...marks, code: true, mengsheeLatexLiteral: true});
            if (warning) warn(warning);
        };
        while (offset < limit) {
            const documentEnd = documentBoundaries.get(offset);
            if (documentEnd !== undefined) {
                literal(offset, documentEnd, "完整 LaTeX 文档的导言和边界已保留为源码，继续排版正文。");
                offset = documentEnd;
                continue;
            }
            const commentEnd = comments.get(offset);
            if (commentEnd !== undefined) {
                offset = commentEnd;
                continue;
            }
            const verbatimEnd = verbatim.get(offset);
            if (verbatimEnd !== undefined && verbatimEnd <= limit) {
                literal(offset, verbatimEnd);
                offset = verbatimEnd;
                continue;
            }
            const token = tokens.get(offset);
            if (token && token.end.n <= limit) {
                offset = token.end.n;
                if (typeof token.display === "boolean") {
                    flush();
                    insertFormula(token, marks);
                } else {
                    pending += token.math === "\\" ? "\n" : token.math;
                }
                continue;
            }
            const start = offset;
            const character = text[offset++];
            if (character === "$" || character === "{" || character === "}") {
                literal(start, offset, "未能配对的 LaTeX 定界符或括号已保留为源码。");
                continue;
            }
            if (character !== "\\") {
                pending += character === "~" ? "\u00a0" : character;
                continue;
            }
            controlWord.lastIndex = offset;
            const command = controlWord.exec(text)?.[0];
            if (!command) {
                const codePoint = offset < limit ? text.codePointAt(offset) : undefined;
                const symbol = codePoint === undefined ? "" : String.fromCodePoint(codePoint);
                offset += symbol.length;
                if (symbol === "\\") pending += "\n";
                else if (symbol && /[$%#&_{} ]/u.test(symbol)) pending += symbol;
                else literal(start, offset, "未能解析的 LaTeX 定界符或转义已保留为源码。");
                continue;
            }
            offset += command.length;
            const mark = commandMarks.get(command);
            if (mark) {
                let argument = offset;
                while (text[argument] === " " || text[argument] === "\t") argument++;
                const end = text[argument] === "{" ? ends.get(argument) : undefined;
                if (end !== undefined && end <= limit && depth < 64) {
                    flush();
                    offset = argument + 1;
                    read({...marks, [mark]: true}, depth + 1, end - 1);
                    offset = end;
                } else {
                    offset = endOfLiteralCommand(text, ends, offset, limit);
                    literal(start, offset, "未能配对或嵌套过深的正文格式命令已保留为源码。");
                }
            } else if (command === "LaTeX" || command === "TeX") {
                // The built-in note uses the LaTeX logo in prose. MathJax
                // draws both logos in math mode, so keep an editable formula.
                flush();
                insertFormula({math: "\\" + command, display: false}, marks);
                if (text.startsWith("{}", offset)) {
                    offset += 2;
                } else {
                    while (text[offset] === " " || text[offset] === "\t") offset++;
                }
            } else if (command === "par" || command === "newline" || command === "linebreak") {
                pending += command === "par" ? "\n\n" : "\n";
                if (text[offset] === " ") offset++;
            } else {
                const textCommands = {textbackslash: "\\", textasciitilde: "~", textasciicircum: "^"};
                if (!Object.hasOwn(textCommands, command)) {
                    offset = endOfLiteralCommand(text, ends, offset, limit);
                    const name = command.length <= 64 ? command : command.slice(0, 64) + "…";
                    literal(start, offset, "正文中的 \\" + name + " 已保留为源码。");
                    continue;
                }
                pending += textCommands[command];
                if (text.startsWith("{}", offset)) offset += 2;
            }
        }
        flush();
    }
    read({}, 0, text.length);
}

export function importLatexDocument(source, findMath) {
    const prepared = prepareSource(source);
    const value = [];
    let children = [];
    let afterDisplay = false;
    let count = 0;
    const warnings = new Set();
    const warn = warning => {
        if (warnings.size < 16) warnings.add(warning);
        else if (!warnings.has(warning)) warnings.add("还有其他未能解析的 LaTeX 片段已保留为源码。");
    };
    function paragraph() {
        value.push({type: "p", children: children.length ? children : [{text: ""}]});
        children = [];
    }
    function text(leaf) {
        let content = leaf.text;
        if (afterDisplay && content.startsWith("\n")) content = content.slice(1);
        if (content) afterDisplay = false;
        const lines = content.split("\n");
        for (const [index, line] of lines.entries()) {
            if (index) paragraph();
            if (line) children.push({...leaf, text: line});
        }
    }

    function insertFormula(token, marks) {
        // Numbered AMS environments remain numbered; display delimiters
        // such as \[...\] preserve their unnumbered layout.
        const numbered = /^\\begin\s*\{(?:equation|align|alignat|gather|multline|flalign|cases|numcases|subnumcases)\}/u.test(token.math);
        const formula = {
            type: "inline_equation",
            id: "math-" + ++count,
            display: token.display,
            numbered,
            texExpression: token.math,
            children: [{text: "", ...marks}]
        };
        if (token.display) {
            if (children.some(leaf => leaf.text === undefined || leaf.text.trim())) paragraph();
            children = [{text: ""}, formula, {text: ""}];
            paragraph();
            afterDisplay = true;
        } else {
            afterDisplay = false;
            if (!children.length) children.push({text: ""});
            children.push(formula, {text: ""});
        }
    }
    const {bodyStart, bodyEnd} = prepared;
    const tokens = new Map(findMath([prepared.text.slice(bodyStart, bodyEnd)]).map(token => [
        token.start.n + bodyStart, {math: token.math, display: token.display, end: {n: token.end.n + bodyStart}}
    ]));
    readProse(prepared, tokens, text, insertFormula, warn);
    if (children.length || !value.length) paragraph();
    return {document: JSON.stringify({version: 1, value}), warnings: [...warnings]};
}

export function documentFromLatex(source, findMath) {
    return importLatexDocument(source, findMath).document;
}

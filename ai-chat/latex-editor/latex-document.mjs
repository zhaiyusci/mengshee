// SPDX-License-Identifier: GPL-2.0-or-later

const commandMarks = new Map([
    ["textbf", "bold"], ["textit", "italic"], ["emph", "italic"],
    ["underline", "underline"], ["texttt", "code"],
    ["textsubscript", "subscript"], ["textsuperscript", "superscript"]
]);
const numberedEnvironments = new Set([
    "equation", "align", "alignat", "gather", "multline", "flalign", "cases", "numcases", "subnumcases"
]);
const mathEnvironments = new Set([
    ...numberedEnvironments, "split", "aligned", "alignedat", "gathered", "array",
    "matrix", "pmatrix", "bmatrix", "Bmatrix", "vmatrix", "Vmatrix", "smallmatrix"
]);

function prepareSource(source) {
    if (typeof source !== "string" || source.length > 250000) {
        throw new Error("LaTeX 源码不能超过 250,000 个字符。");
    }
    // Mask comments and verbatim without changing offsets or line breaks.
    // A displayed literal can then recover the exact original fragment.
    const original = source.replace(/\r\n?/g, "\n");
    const comments = new Map();
    const verbatim = new Map();
    const tokens = /\\[^\n]|%[^\n]*/gu;
    const verb = /\\verb\*?([^a-zA-Z\s])/uy;
    const block = /\\begin[ \t]*\{(verbatim\*?)\}/uy;
    const endBlock = /^[ \t]*\\end[ \t]*\{(verbatim\*?)\}/gmu;
    const masked = [];
    let previous = 0;
    let token;
    while ((token = tokens.exec(original))) {
        const start = token.index;
        let end = tokens.lastIndex;
        if (token[0][0] === "%") {
            comments.set(start, end);
        } else {
            verb.lastIndex = block.lastIndex = start;
            const inline = verb.exec(original);
            const environment = inline ? undefined : block.exec(original);
            if (inline) {
                const newline = original.indexOf("\n", verb.lastIndex);
                const lineEnd = newline < 0 ? original.length : newline;
                const close = original.indexOf(inline[1], verb.lastIndex);
                end = close < 0 || close >= lineEnd ? lineEnd : close + inline[1].length;
            } else if (environment) {
                endBlock.lastIndex = block.lastIndex;
                let close;
                do {
                    close = endBlock.exec(original);
                } while (close && close[1] !== environment[1]);
                end = close ? endBlock.lastIndex : original.length;
            } else {
                continue;
            }
            verbatim.set(start, end);
        }
        masked.push(original.slice(previous, start), original.slice(start, end).replace(/[^\n]/g, " "));
        tokens.lastIndex = previous = end;
    }
    const text = masked.join("") + original.slice(previous);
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

// Match only TeX boundaries. MathJax validates and typesets the formula later.
// Separate brace scopes prevent a dollar in a group from closing its parent.
function scanMath({original, text, bodyStart, bodyEnd}, groups) {
    const result = new Map();
    const scopes = [{end: -1, openings: new Map()}];
    const boundaries = /\\(begin|end)\s*\{([a-zA-Z]+\*?)\}|\\([()[\]])|\\[^\n]|\$\$?|[{}]|\n[ \t]*\n/gu;
    const explicit = {"(": "(", ")": "(", "[": "[", "]": "["};
    boundaries.lastIndex = bodyStart;
    let paragraph = 0;
    let match;
    while ((match = boundaries.exec(text)) && boundaries.lastIndex <= bodyEnd) {
        const [symbol, environmentCommand, environment, delimiter] = match;
        if (symbol[0] === "\n") {
            // A blank line ends prose even if the previous inline delimiter
            // was never closed. Let later paragraphs start a fresh formula.
            paragraph++;
            continue;
        }
        if (symbol === "{") {
            const end = groups.get(match.index);
            if (end !== undefined) scopes.push({end: end - 1, openings: new Map()});
            continue;
        }
        if (symbol === "}") {
            if (scopes.at(-1).end === match.index) scopes.pop();
            continue;
        }
        const isEnvironment = environmentCommand !== undefined;
        if (isEnvironment && !mathEnvironments.has(environment.replace(/\*$/, ""))) continue;
        const key = isEnvironment ? environment : delimiter ? explicit[delimiter] : symbol;
        if (!isEnvironment && !delimiter && symbol[0] !== "$") continue;

        const {openings} = scopes.at(-1);
        const candidates = openings.get(key) ?? [];
        if ((key === "$" || key === "(") && candidates.length && candidates.at(-1).paragraph !== paragraph) {
            candidates.length = 0;
        }
        const opening = isEnvironment ? environmentCommand === "begin" : delimiter
            ? delimiter === "(" || delimiter === "[" : !candidates.length;
        if (opening) {
            candidates.push({start: match.index, content: isEnvironment ? match.index : boundaries.lastIndex, paragraph});
            openings.set(key, candidates);
            continue;
        }
        const candidate = candidates.pop();
        if (candidate && (isEnvironment || match.index > candidate.content)) {
            const end = boundaries.lastIndex;
            result.set(candidate.start, {
                math: original.slice(candidate.content, isEnvironment ? end : match.index),
                end,
                display: key !== "$" && key !== "("
            });
        }
    }
    return result;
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
function readProse(prepared, tokens, ends, insert, insertFormula, warn) {
    const {original, text, comments, verbatim, documentBoundaries} = prepared;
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
            if (token && token.end <= limit) {
                offset = token.end;
                flush();
                insertFormula(token, marks);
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

export function importLatexDocument(source) {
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
        const numbered = numberedEnvironments.has(/^\\begin\s*\{([a-zA-Z]+)\}/u.exec(token.math)?.[1]);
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
    const groups = groupEnds(prepared.text, prepared.verbatim);
    readProse(prepared, scanMath(prepared, groups), groups, text, insertFormula, warn);
    if (children.length || !value.length) paragraph();
    return {document: JSON.stringify({version: 1, value}), warnings: [...warnings]};
}

export function documentFromLatex(source) {
    return importLatexDocument(source).document;
}

const exportMarks = new Map([...commandMarks].map(([command, mark]) => [mark, command]));
const escapedCharacters = {"\\": "\\textbackslash{}", "~": "\\textasciitilde{}", "^": "\\textasciicircum{}"};

function exportedCode(leaf) {
    let spelling = leaf.text.replace(/[\\{}$%#&_~^]/g, character => escapedCharacters[character] ?? "\\" + character);
    // Vulgar applies text marks in the order in the saved leaf. Match only
    // the inner code command so any outer styling the user applied survives.
    for (const mark of Object.keys(leaf)) {
        const command = exportMarks.get(mark);
        if (command && leaf[mark] === true) spelling = `\\${command}{${spelling}}`;
        if (mark === "code") break;
    }
    return spelling;
}

export function restoreLiteralLatex(exportedLatex, document) {
    if (typeof document !== "string" || !document.includes('"mengsheeLatexLiteral"') || exportedLatex.length > 250000 || exportedLatex.includes("\r")) {
        return exportedLatex;
    }
    const candidates = new Map();
    const nodes = [...JSON.parse(document).value];
    while (nodes.length) {
        const node = nodes.pop();
        if (Array.isArray(node.children)) {
            for (const child of node.children) nodes.push(child);
        }
        if (typeof node.text !== "string" || !node.text || node.code !== true) continue;
        const code = exportedCode(node);
        const candidate = candidates.get(code) ?? {count: 0, allLiteral: true, text: node.text, offsets: []};
        candidate.count++;
        candidate.allLiteral &&= node.mengsheeLatexLiteral === true;
        candidates.set(code, candidate);
    }
    if (![...candidates.values()].some(candidate => candidate.allLiteral)) return exportedLatex;

    const prepared = prepareSource(exportedLatex);
    // Use the original offsets and skip formulas that contain the same code.
    const ends = groupEnds(prepared.text, prepared.verbatim);
    const math = [...scanMath(prepared, ends)].sort(([left], [right]) => left - right);
    let mathIndex = 0;
    let nextProse = 0;
    for (const command of prepared.text.matchAll(/\\\\|\\texttt\{/g)) {
        const start = command.index;
        while (math[mathIndex]?.[0] < start) {
            nextProse = Math.max(nextProse, math[mathIndex++][1].end);
        }
        if (start < nextProse) continue;
        const end = ends.get(start + command[0].length - 1);
        if (end === undefined) continue;
        const candidate = candidates.get(exportedLatex.slice(start, end));
        if (candidate?.allLiteral) candidate.offsets.push({start, end, text: candidate.text});
    }
    // An identical ordinary code leaf or an extra occurrence makes the
    // source position ambiguous. In that case keep the SDK's spelling.
    const replacements = [...candidates.values()].flatMap(candidate =>
        candidate.count === candidate.offsets.length ? candidate.offsets : []).sort((left, right) => left.start - right.start);
    const result = [];
    let offset = 0;
    for (const {start, end, text} of replacements) {
        if (start < offset) continue;
        result.push(exportedLatex.slice(offset, start), text);
        offset = end;
    }
    return result.join("") + exportedLatex.slice(offset);
}

// SPDX-License-Identifier: GPL-2.0-or-later
"use strict";

const fs = require("node:fs");
const path = require("node:path");

const aiChat = path.resolve(__dirname, "..");
const target = path.join(aiChat, "src", "latex-editor");
const referenceRoot = process.env.TORMULAEXT_WEB_ROOT;
const reference = path.resolve(referenceRoot || path.join(aiChat, "..", "..", "Tormulaext", "artifacts", "web"));

function replaceEditorHook(js, pattern, replacement, name) {
    if ([...js.matchAll(new RegExp(pattern, "g"))].length !== 1) {
        throw new Error(`The Tormulaext ${name} hook changed. Update the Mengshee editor adapter.`);
    }
    return js.replace(pattern, replacement);
}

function adaptFormulaRecovery(staged) {
    // Tormulaext's built assets treat an error in one formula as a document
    // export failure. Keep its per-formula editing model and recover in the DOM.
    const rejectInvalidBlock = /if\(await ([\w$]+)\.fonts\.ready,[\w$]+\.querySelector\("mjx-container \.math-invalid-source,mjx-merror"\)\)throw Error\("[^"]*"\);/;
    const documentEntry = path.join(staged, "document.js");
    let entry = fs.readFileSync(documentEntry, "utf8");
    entry = replaceEditorHook(entry, rejectInvalidBlock, "await $1.fonts.ready;", "document export");
    entry = replaceEditorHook(entry,
        /(\b([\w$]+)\.textContent=[\w$]+,[\s\S]{0,140}?await MathJax\.typesetPromise\(\[\2\]\)[\s\S]{0,110}?let ([\w$]+)=\2\.querySelector\("mjx-merror"\);)if\(\3\)throw new Error\(\3\.textContent\|\|[\w$]+\("MathJax [^"]+"\)\);(?=[\s\S]{0,450}?\.typesetClear\(\[([\w$]+)\.element\]\))/,
        "$1if($3)globalThis.mengsheeRenderLiteralMath($2,$4.model.exportLatex(),$3.textContent);",
        "formula rendering");
    entry = replaceEditorHook(entry,
        /:typeof ([\w$]+)\.text=="string"\?\{type:"text",text:\1\.text,marks:Object\.keys\(\1\)/,
        ':$1.mengsheeLatexLiteral===!0&&typeof $1.text=="string"?{type:"latexFragment",text:$1.text}$&',
        "LaTeX export");
    fs.writeFileSync(documentEntry, entry);

    const chunks = path.join(staged, "chunks");
    const printFiles = fs.readdirSync(chunks).filter(file => /^print-document-.*\.js$/.test(file));
    if (printFiles.length !== 1) {
        throw new Error("The Tormulaext print module changed. Update the Mengshee editor adapter.");
    }
    const printPath = path.join(chunks, printFiles[0]);
    let print = fs.readFileSync(printPath, "utf8");
    print = replaceEditorHook(print, rejectInvalidBlock, "await $1.fonts.ready;", "print export");
    print = replaceEditorHook(print,
        /(\b([\w$]+)\.querySelector\("mjx-merror"\)\))throw Error\("A formula could not be typeset for PDF export\."\)/,
        '$1{globalThis.mengsheeRenderLiteralMath($2,$2.dataset.slateTexExpression??$2.dataset.exportMathSource??"",$2.querySelector("mjx-merror")?.textContent)}',
        "formula printing");
    fs.writeFileSync(printPath, print);
}

function stage() {
    const htmlPath = path.join(reference, "document.html");
    if (!fs.existsSync(htmlPath)) {
        if (!referenceRoot && process.argv.includes("--optional")) {
            console.warn("Tormulaext editor assets unavailable. Set TORMULAEXT_WEB_ROOT to the built artifacts/web directory to enable the LaTeX editor.");
            return;
        }
        throw new Error(`Missing ${htmlPath}. Build Tormulaext's offline web editor first (npm run build:web in Tormulaext).`);
    }
    const source = fs.realpathSync(reference);
    if (source === target || source.startsWith(target + path.sep) || target.startsWith(source + path.sep)) {
        throw new Error("The source and destination editor directories must be separate.");
    }
    for (const file of ["document.js", "document.css", "render.html", "asset-version.txt", "LICENSE", "THIRD_PARTY_NOTICES.md"]) {
        if (!fs.statSync(path.join(source, file), { throwIfNoEntry: false })?.isFile()) {
            throw new Error(`The Tormulaext editor bundle is incomplete. Missing ${file} in ${source}.`);
        }
    }
    const module = '<script type="module" src="document.js"></script>';
    const html = fs.readFileSync(htmlPath, "utf8");
    if (!html.includes(module)) {
        throw new Error("The Tormulaext document entry point changed. Update the Mengshee editor adapter.");
    }
    const csp = "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data: blob:; font-src 'self' data:; media-src 'self' blob: data:; connect-src 'self' ipc: http://ipc.localhost https://ipc.localhost; object-src 'none'; base-uri 'none'; form-action 'none'";
    const adaptedHtml = html
        .replace("<head>", `<head>\n<meta http-equiv="Content-Security-Policy" content="${csp}">`)
        .replace(/<title>[^<]*<\/title>/, "<title>Mengshee · LaTeX 笔记</title>")
        .replace(module, '<script type="module" src="mengshee-adapter.js"></script>');

    // Copy into our own staging tree before replacing the generated assets.
    const work = fs.mkdtempSync(path.join(aiChat, ".latex-editor-"));
    const staged = path.join(work, "next");
    const previous = path.join(work, "previous");
    try {
        fs.cpSync(source, staged, { recursive: true });
        adaptFormulaRecovery(staged);
        fs.writeFileSync(path.join(staged, "document.html"), adaptedHtml);
        for (const file of ["mengshee-adapter.js", "latex-document.mjs", "mengshee-adapter.css"]) {
            fs.copyFileSync(path.join(aiChat, "latex-editor", file), path.join(staged, file));
        }
        if (fs.existsSync(target)) fs.renameSync(target, previous);
        try {
            fs.renameSync(staged, target);
        } catch (error) {
            if (fs.existsSync(previous)) fs.renameSync(previous, target);
            throw error;
        }
    } finally {
        fs.rmSync(work, { recursive: true, force: true });
    }
    console.log(`Staged full Tormulaext editor ${fs.readFileSync(path.join(target, "asset-version.txt"), "utf8").trim()} in ${target}`);
}

try {
    stage();
} catch (error) {
    console.error(error.message);
    process.exitCode = 1;
}

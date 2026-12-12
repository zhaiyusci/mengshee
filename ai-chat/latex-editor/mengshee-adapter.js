// SPDX-License-Identifier: GPL-2.0-or-later
import {createBlockRenderer, createPrintRenderer, mountBlockEditor} from "./sdk-client.js";
import {importLatexDocument, restoreLiteralLatex} from "./latex-document.mjs";

const invoke = window.__TAURI__.core.invoke;
const get = id => document.getElementById(id);
const sdkOptions = {
    baseUrl: "./sdk/",
    locale: "zh-CN",
    features: {
        equationNumbering: false,
        mathFonts: "default",
        excalidraw: false,
        mermaid: false,
        citations: false
    }
};
const message = error => String(error?.message || error);
const inRange = (value, low, high) => Number.isFinite(value) && value >= low && value <= high;
const hexColor = value => /^#[0-9a-f]{6}$/i.test(value);
const literalWarning = "部分 LaTeX 片段按源码显示。";

function initialSettings(data) {
    const saved = data.settings || {};
    const paddingPt = inRange(saved.paddingPt, 0, 144) ? saved.paddingPt : 0;
    const widthPt = inRange(data.widthPoints, 1, 14400) ? data.widthPoints : 360;
    return {
        layoutWidthPt: widthPt + 2 * paddingPt,
        paddingPt,
        fontSize: inRange(data.fontSizePoints, 1, 200) ? data.fontSizePoints : inRange(saved.fontSize, 1, 200) ? saved.fontSize : 10,
        lineSpacing: inRange(saved.lineSpacing, 0.5, 4) ? saved.lineSpacing : 1.2,
        verticalAlign: saved.verticalAlign || "top",
        color: hexColor(data.color) ? data.color : hexColor(saved.color) ? saved.color : "#000000",
        fillColor: hexColor(saved.fillColor) ? saved.fillColor : "",
        borderColor: hexColor(saved.borderColor) ? saved.borderColor : "#64748b",
        borderWidthPt: inRange(saved.borderWidthPt, 0, 24) ? saved.borderWidthPt : 0
    };
}

function nativeDocument(document, data, settings) {
    let literal = false;
    const envelope = JSON.parse(document, (_key, value) => {
        if (value?.mengsheeLatexLiteral === true) literal = true;
        return value;
    });
    if (envelope?.version !== 1 || !Array.isArray(envelope.value)) throw new Error("无法读取笔记的编辑数据。");
    const saved = data.settings || {};
    const typography = envelope.typography || {};
    envelope.typography = {
        bodyFont: typography.bodyFont ?? saved.bodyFont ?? "",
        bodyPt: settings.fontSize,
        mathFont: typography.mathFont ?? saved.mathFont ?? "mathjax-newcm",
        mathPt: typography.mathPt === undefined ? (saved.mathFontSize ?? null) : typography.mathPt
    };
    return {document: JSON.stringify(envelope), warnings: literal ? [literalWarning] : []};
}

function importedDocument(source, data, settings) {
    const imported = importLatexDocument(source);
    const normalized = nativeDocument(imported.document, data, settings);
    return {document: normalized.document, warnings: imported.warnings};
}

function readNote(data, settings, load = () => {}) {
    if (data.document) {
        try {
            const saved = nativeDocument(data.document, data, settings);
            load(saved.document);
            return saved;
        } catch {
            const recovered = importedDocument(data.source || "", data, settings);
            load(recovered.document);
            return {...recovered, warnings: ["已从 LaTeX 源码恢复笔记。", ...recovered.warnings]};
        }
    }
    const imported = importedDocument(data.source || "", data, settings);
    load(imported.document);
    return imported;
}

function settingsWithTypography(settings, document) {
    const {bodyPt, bodyFont, mathFont, mathPt} = JSON.parse(document).typography;
    return {...settings, fontSize: bodyPt, bodyFont, mathFont, mathFontSize: mathPt};
}

function sourceFromEditor(session, document) {
    const latex = session.editor.exportLatex();
    return latex === session.baselineLatex ? session.source : restoreLiteralLatex(latex, document);
}

function settingsFromSnapshot(session, {version, kind, document, equationNumberOffset, ...settings}) {
    // Preserve widths of legacy notes that exceed the SDK editor's outer limit.
    if (settings.layoutWidthPt === session.editorWidth && settings.paddingPt === session.settings.paddingPt) {
        settings.layoutWidthPt = session.settings.layoutWidthPt;
    }
    return {...settings, verticalAlign: session.settings.verticalAlign};
}

function sessionArgs(sessionId) {
    return sessionId === undefined ? {} : {sessionId};
}

function innerWidth(settings) {
    return settings.layoutWidthPt - 2 * settings.paddingPt;
}

async function printLayout(renderer, document, settings, widthPt) {
    const block = renderer.block;
    renderer.block = null;
    try {
        // The PDF appearance contains only the note's content. Qt draws its frame.
        return await block.render({...settings, document, layoutWidthPt: widthPt, paddingPt: 0, fillColor: "", borderWidthPt: 0});
    } catch {
        // The SDK block renderer rejects malformed formulas. Use the literal policy below.
    } finally {
        // MathJax definitions persist within a block iframe. Give each note its own.
        block.dispose();
    }

    const literal = renderer.literal ??= await createPrintRenderer(sdkOptions);
    const output = await literal.document(document, {widthPt}, {
        invalidFormula: "literal",
        background: "transparent",
        paragraphSpacing: "compact",
        lineSpacing: settings.lineSpacing,
        textColor: settings.color
    });
    const parsed = new DOMParser().parseFromString(output, "text/html");
    const heightPt = Number(parsed.querySelector('meta[name="vn-page-height-pt"]')?.content);
    // The SDK measured the annotation to its content. Stock print layout may
    // emit a blank trailing page for vertical paint overflow below that box.
    const html = output.replace("</head>",
        "<style>@media print { html, body { overflow-y: clip !important; overflow-x: visible !important; } }</style></head>");
    return {html, heightPt};
}

async function print(renderer, source, document, settings, sessionId) {
    const widthPt = innerWidth(settings);
    renderer.block ??= await createBlockRenderer(sdkOptions);
    const {html, heightPt} = await printLayout(renderer, document, settings, widthPt);
    if (!inRange(heightPt, 1, 14400)) throw new Error("无法测量 LaTeX 批注的排版高度。");
    await invoke("latex_print", {
        ...sessionArgs(sessionId),
        html,
        widthPt,
        heightPt,
        result: {source, document, settings}
    });
}

function installEditor(renderer) {
    const panel = get("officeBlockPanel");
    const editorMount = get("editorMount");
    const status = get("blockStatus");
    const saveButton = get("officeSave");
    const closeButton = get("officeCancel");
    const sourceButton = get("noteSource");
    const sourceDialog = get("sourceDialog");
    const sourceText = get("sourceText");
    const sourceStatus = get("sourceStatus");
    const applySource = get("applySource");
    const closeDialog = get("closeDialog");
    let active = null;

    function showWarnings(warnings) {
        status.textContent = warnings[0] || "";
        status.title = warnings.join("\n");
    }

    function setBusy(session, busy) {
        session.busy = busy;
        if (active !== session) return;
        sourceButton.disabled = busy;
        applySource.disabled = busy;
        saveButton.disabled = busy || !session.ready;
        session.editor.frame.inert = busy;
    }

    function release(session) {
        if (active !== session) return;
        active = null;
        editorMount.inert = true;
        closeDialog.returnValue = "continue";
        if (closeDialog.open) closeDialog.close();
        if (sourceDialog.open) sourceDialog.close();
        sourceText.value = "";
        sourceStatus.textContent = "";
        showWarnings([]);
        saveButton.disabled = true;
    }

    async function work(session, operation) {
        setBusy(session, true);
        session.pending = Promise.resolve().then(operation);
        try {
            return await session.pending;
        } finally {
            session.pending = null;
            setBusy(session, false);
        }
    }

    async function complete(session, operation) {
        if (active !== session || session.busy) return;
        try {
            await work(session, operation);
            release(session);
            session.resolve();
        } catch (error) {
            if (active === session) status.textContent = message(error);
        }
    }

    async function save() {
        const session = active;
        if (!session?.ready || session.busy) return;
        status.textContent = "正在生成 PDF 批注…";
        await complete(session, async () => {
            const snapshot = session.editor.saveBlock();
            const document = snapshot.document;
            const source = sourceFromEditor(session, document);
            const settings = settingsFromSnapshot(session, snapshot);
            await print(renderer, source, document, settings, session.sessionId);
        });
    }

    function cancel(session) {
        return complete(session, () => invoke("latex_cancel", sessionArgs(session.sessionId)));
    }

    async function close() {
        const session = active;
        if (!session || session.busy) return;
        if (session.sourceChanged || session.editor.isDirty()
            || (sourceDialog.open && sourceText.value !== session.originalSource)) {
            if (!closeDialog.open) {
                closeDialog.returnValue = "continue";
                closeDialog.showModal();
            }
        } else {
            await cancel(session);
        }
    }

    closeDialog.addEventListener("close", () => {
        const session = active;
        if (!session) return;
        if (closeDialog.returnValue === "save") {
            void (async () => {
                if (sourceDialog.open && !(await apply(session))) return;
                if (active === session) await save();
            })();
        } else if (closeDialog.returnValue === "discard") {
            void cancel(session);
        }
    });
    closeButton.onclick = () => void close();
    saveButton.onclick = () => void save();
    window.mengsheeLatexClose = close;
    window.mengsheeLatexAbandon = async sessionId => {
        const session = active;
        if (!session || session.sessionId !== sessionId) return;
        release(session);
        try {
            await session.pending;
        } catch {
            // A disconnected client has no response to receive.
        }
        session.resolve();
    };

    sourceButton.onclick = () => {
        const session = active;
        if (!session?.ready || session.busy || sourceDialog.open) return;
        sourceStatus.textContent = "";
        try {
            session.originalSource = sourceFromEditor(session, session.editor.saveBlock().document);
            sourceText.value = session.originalSource;
            sourceDialog.showModal();
            sourceText.focus();
        } catch (error) {
            status.textContent = message(error);
        }
    };

    async function finishLoad(session, warnings) {
        const {editor} = session;
        try {
            await editor.settle();
        } catch (error) {
            // The public print API can preserve unrenderable formulas as
            // literal source. Leave the document editable when preview fails.
            warnings = [...warnings, message(error)];
        }
        editor.markSaved(editor.save());
        session.baselineLatex = editor.exportLatex();
        return warnings;
    }

    async function apply(session) {
        if (active !== session || session.busy) return false;
        const updated = sourceText.value;
        if (updated === session.originalSource) {
            sourceDialog.close();
            return true;
        }
        try {
            const warnings = await work(session, async () => {
                const snapshot = session.editor.saveBlock();
                const imported = importLatexDocument(updated);
                session.editor.loadBlock({...snapshot, document: imported.document});
                return finishLoad(session, imported.warnings);
            });
            if (active !== session) return false;
            showWarnings(warnings);
            session.source = updated;
            session.sourceChanged = true;
            sourceDialog.close();
            return true;
        } catch (error) {
            if (active === session) sourceStatus.textContent = message(error);
            return false;
        }
    }
    applySource.onclick = () => { if (active) void apply(active); };

    panel.hidden = false;
    return async ({data, sessionId}, editor, persistent) => {
        const settings = initialSettings(data);
        const editorWidth = Math.min(14400, settings.layoutWidthPt);
        const session = {sessionId, editor, settings, editorWidth, source: data.source || "", sourceChanged: false, ready: false};
        const finished = new Promise(resolve => { session.resolve = resolve; });
        active = session;
        editorMount.inert = false;
        setBusy(session, true);
        try {
            const note = readNote(data, settings, document => editor.loadBlock({...settings, layoutWidthPt: editorWidth, document}));
            const warnings = await finishLoad(session, note.warnings);
            if (editorWidth < settings.layoutWidthPt) warnings.unshift("预览宽度限于 14400 pt。保留原宽度，除非在编辑器中调整宽度或留白。");
            session.ready = true;
            setBusy(session, false);
            if (active === session) {
                showWarnings(warnings);
                if (persistent) await invoke("latex_show", sessionArgs(sessionId));
            }
            await finished;
        } catch (error) {
            if (active === session) throw error;
            await finished;
        } finally {
            release(session);
        }
    };
}

async function processRequest(request, renderer, editor, edit, persistent) {
    const {data, mode, sessionId} = request;
    if (mode === "edit") {
        await edit(request, editor, persistent);
    } else {
        const settings = initialSettings(data);
        const {document} = readNote(data, settings);
        await print(renderer, data.source || "", document, settingsWithTypography(settings, document), sessionId);
    }
}

async function warmRenderer(renderer) {
    const sample = {source: "LaTeX \\(\\frac{1}{2}\\)"};
    const settings = initialSettings(sample);
    try {
        const {document} = readNote(sample, settings);
        await renderer.render({...settings, document});
    } catch {
        // Preloading is speculative. Report rendering failures on real notes.
    }
}

async function serve(role, renderer) {
    const edit = role === "edit" ? installEditor(renderer) : undefined;
    let editor;
    try {
        [, editor] = await Promise.all([
            warmRenderer(renderer.block),
            edit && mountBlockEditor(get("editorMount"), sdkOptions)
        ]);
        await invoke("latex_ready");
        for (;;) {
            const request = await invoke("latex_next_request");
            if (!request) return;
            try {
                if (request.mode !== role) throw new Error("LaTeX 编辑器收到不匹配的会话。");
                await processRequest(request, renderer, editor, edit, true);
            } catch (error) {
                await invoke("latex_fail", {...sessionArgs(request.sessionId), error: message(error)});
            }
            renderer.block ??= await createBlockRenderer(sdkOptions);
            if (editor) {
                // Each SDK frame owns its TeX definitions and transient UI.
                // Replace it while the window is hidden, before the next note.
                editor.dispose();
                editor = await mountBlockEditor(get("editorMount"), sdkOptions);
            }
        }
    } finally {
        editor?.dispose();
    }
}

let initial;
window.mengsheeLatexClose = () => invoke("latex_cancel", sessionArgs(initial?.sessionId));
try {
    initial = await invoke("latex_request");
    const renderer = {block: await createBlockRenderer(sdkOptions), literal: null};
    try {
        if (initial.mode === "warm") {
            await serve(initial.data.role, renderer);
        } else {
            const edit = initial.mode === "edit" ? installEditor(renderer) : undefined;
            const editor = edit && await mountBlockEditor(get("editorMount"), sdkOptions);
            try {
                await processRequest(initial, renderer, editor, edit, false);
            } finally {
                editor?.dispose();
            }
        }
    } finally {
        renderer.block?.dispose();
        renderer.literal?.dispose();
    }
} catch (error) {
    await invoke("latex_fail", {...sessionArgs(initial?.sessionId), error: message(error)});
}

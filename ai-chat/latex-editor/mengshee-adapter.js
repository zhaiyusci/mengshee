// SPDX-License-Identifier: GPL-2.0-or-later
import {importLatexDocument} from "./latex-document.mjs";

const invoke = window.__TAURI__.core.invoke;
const get = id => document.getElementById(id);
const message = error => String(error?.message || error);
const settingsKeys = [
    "layoutWidthPt", "fontSize", "bodyFont", "mathFont", "mathFontSize", "paddingPt",
    "lineSpacing", "verticalAlign", "color", "fillColor", "borderColor", "borderWidthPt"
];

function settingsOf(value) {
    return Object.fromEntries(settingsKeys.filter(key => value?.[key] !== undefined).map(key => [key, value[key]]));
}

function initialSettings(data, renderOnly) {
    const saved = settingsOf(data.settings);
    const paddingPt = saved.paddingPt ?? 0;
    const width = data.widthPoints > 0 ? data.widthPoints : 360;
    const outer = width + 2 * paddingPt;
    return {
        ...saved, paddingPt, layoutWidthPt: outer,
        fontSize: data.fontSizePoints > 0 ? data.fontSizePoints : saved.fontSize || 10,
        color: /^#[\da-f]{6}$/i.test(data.color) ? data.color : saved.color || "#000000",
        renderOnly: renderOnly || outer < 30 || outer > 2000
    };
}

function finder() {
    const FindTeX = window.MathJax._.input.tex.FindTeX.FindTeX;
    const scanner = new FindTeX({
        inlineMath: [["$", "$"], ["\\(", "\\)"]],
        displayMath: [["$$", "$$"], ["\\[", "\\]"]],
        processEscapes: true,
        processEnvironments: true,
        processRefs: false
    });
    return input => scanner.findMath(input);
}

function savedDocument(source) {
    let literal = false;
    JSON.parse(source, (_key, value) => {
        if (value?.mengsheeLatexLiteral === true) literal = true;
        return value;
    });
    return {document: source, warnings: literal ? ["部分 LaTeX 片段按源码显示。"] : []};
}

async function loadRequest(editor, data, settings, findMath) {
    if (data.document) {
        try {
            const saved = savedDocument(data.document);
            await editor.load({ ...settings, document: saved.document, latex: "" });
            return saved.warnings;
        } catch {
            const recovered = importLatexDocument(data.source || "", findMath);
            await editor.load({ ...settings, document: recovered.document, latex: "" });
            return ["已从 LaTeX 源码恢复笔记。", ...recovered.warnings];
        }
    }
    const imported = importLatexDocument(data.source || "", findMath);
    await editor.load({ ...settings, document: imported.document, latex: "" });
    return imported.warnings;
}

// Used by both the editor and the separate print document for a failed formula.
globalThis.mengsheeRenderLiteralMath = (container, source, detail) => {
    const code = container.ownerDocument.createElement("code");
    code.textContent = source;
    code.title = detail || "此公式按 LaTeX 源码显示";
    code.style.fontFamily = "monospace";
    code.style.whiteSpace = "pre-wrap";
    code.style.overflowWrap = "anywhere";
    container.replaceChildren(code);
};

function sessionArgs(sessionId) {
    return sessionId === undefined ? {} : {sessionId};
}

async function print(editor, source, sourceRequired, sessionId) {
    const block = await editor.exportBlock();
    // The export has already sized the annotation to its content. Chromium
    // can emit another blank page for overflow outside that measured sheet.
    const html = block.html.replace("</head>",
        "<style>@media print { html, body { overflow-y: clip !important; overflow-x: visible !important; } }</style></head>");
    await invoke("latex_print", {
        ...sessionArgs(sessionId),
        html,
        widthPt: block.layoutWidthPt - 2 * block.paddingPt,
        heightPt: block.contentHeightPt,
        result: {
            source: sourceRequired ? block.latex : source,
            document: block.document,
            settings: settingsOf(block)
        }
    });
}

function installEditor(editor, findMath) {
    const status = get("blockStatus");
    const saveButton = get("officeSave");
    const closeButton = get("officeCancel");
    const style = document.createElement("link");
    style.rel = "stylesheet";
    style.href = "mengshee-adapter.css";
    document.head.append(style);
    get("officeBlockPanel").querySelector("header strong").textContent = "LaTeX 笔记";
    saveButton.textContent = "写入 PDF";
    closeButton.textContent = "关闭";

    const sourceButton = document.createElement("button");
    sourceButton.type = "button";
    sourceButton.textContent = "LaTeX 源码";
    closeButton.before(sourceButton);

    const sourceDialog = document.createElement("dialog");
    sourceDialog.className = "mengshee-source";
    sourceDialog.setAttribute("aria-labelledby", "mengsheeSourceTitle");
    sourceDialog.innerHTML = '<h2 id="mengsheeSourceTitle">笔记源码</h2><textarea aria-label="LaTeX 源码" spellcheck="false"></textarea><p role="status"></p><form method="dialog"><button>返回编辑器</button><button type="button">应用源码</button></form>';
    document.body.append(sourceDialog);
    const sourceText = sourceDialog.querySelector("textarea");
    const sourceStatus = sourceDialog.querySelector("p");
    const applySource = sourceDialog.querySelector("button[type=button]");

    const closeDialog = document.createElement("dialog");
    closeDialog.className = "mengshee-close";
    closeDialog.setAttribute("aria-labelledby", "mengsheeCloseTitle");
    closeDialog.innerHTML = '<h2 id="mengsheeCloseTitle">写入这条笔记的修改？</h2><form method="dialog"><button value="continue" autofocus>继续编辑</button><button value="discard">放弃修改</button><button value="save">写入 PDF</button></form>';
    document.body.append(closeDialog);

    let active = null;

    function loaded(session, warnings) {
        session.ready = true;
        saveButton.disabled = false;
        status.textContent = warnings.length > 1 ? "部分 LaTeX 片段按源码显示。" : warnings[0] || "";
        status.title = warnings.join("\n");
    }

    function release(session) {
        if (active !== session) return;
        active = null;
        closeDialog.returnValue = "continue";
        if (closeDialog.open) closeDialog.close();
        if (sourceDialog.open) sourceDialog.close();
        sourceText.value = "";
        sourceStatus.textContent = "";
        status.textContent = "";
        status.title = "";
        saveButton.disabled = true;
        applySource.disabled = false;
    }
    async function work(session, operation) {
        session.busy = true;
        session.pending = Promise.resolve().then(operation);
        try {
            return await session.pending;
        } finally {
            session.pending = null;
            session.busy = false;
        }
    }
    async function complete(session, operation) {
        if (active !== session || session.busy) return;
        saveButton.disabled = true;
        try {
            await work(session, operation);
            release(session);
            session.resolve();
        } catch (error) {
            if (active === session) {
                status.textContent = message(error);
                saveButton.disabled = !session.ready;
            }
        }
    }
    async function save() {
        const session = active;
        if (!session?.ready || session.busy) return;
        status.textContent = "正在生成 PDF 批注…";
        await complete(session, () => print(editor, session.source, editor.isDirty(), session.sessionId));
    }
    async function close() {
        const session = active;
        if (!session || session.busy) return;
        if ((session.ready && (session.sourceChanged || editor.isDirty())) || (sourceDialog.open && sourceText.value !== session.originalSource)) {
            if (!closeDialog.open) {
                closeDialog.returnValue = "continue";
                closeDialog.showModal();
            }
        } else {
            await complete(session, () => invoke("latex_cancel", sessionArgs(session.sessionId)));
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
            void complete(session, () => invoke("latex_cancel", sessionArgs(session.sessionId)));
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

    sourceButton.onclick = async () => {
        const session = active;
        if (!session || session.busy || sourceDialog.open) return;
        sourceStatus.textContent = "";
        try {
            session.originalSource = session.ready && editor.isDirty()
                ? await work(session, async () => (await editor.exportBlock(false)).latex) : session.source;
        } catch (error) {
            // Existing formulas retain their own source dialog for repairing errors.
            if (active === session) status.textContent = message(error);
            return;
        }
        if (active !== session) return;
        sourceText.value = session.originalSource;
        sourceDialog.showModal();
        sourceText.focus();
    };
    async function apply(session) {
        if (active !== session || session.busy) return false;
        const updated = sourceText.value;
        if (session.ready && updated === session.originalSource) {
            sourceDialog.close();
            return true;
        }
        applySource.disabled = true;
        try {
            const imported = importLatexDocument(updated, findMath);
            await work(session, async () => {
                const input = session.ready ? {...session.settings, ...settingsOf(await editor.exportBlock(false))} : session.settings;
                if (active === session) await editor.load({ ...input, document: imported.document, latex: "" });
            });
            if (active !== session) return false;
            loaded(session, imported.warnings);
            session.source = updated;
            session.sourceChanged = true;
            sourceDialog.close();
            return true;
        } catch (error) {
            if (active === session) sourceStatus.textContent = message(error);
            return false;
        } finally {
            if (active === session) applySource.disabled = false;
        }
    }
    applySource.onclick = () => { if (active) void apply(active); };

    return async ({data, sessionId}, persistent) => {
        const settings = initialSettings(data, false);
        const session = {sessionId, settings, source: data.source || "", sourceChanged: false, originalSource: "", ready: false, busy: true};
        const finished = new Promise(resolve => { session.resolve = resolve; });
        active = session;
        saveButton.disabled = true;
        try {
            try {
                const warnings = await loadRequest(editor, data, settings, findMath);
                if (active === session) loaded(session, warnings);
            } catch (error) {
                if (active === session) {
                    await editor.load({ ...settings, document: importLatexDocument("", findMath).document, latex: "" });
                    if (active === session) status.textContent = message(error);
                }
            }
            session.busy = false;
            if (persistent && active === session) await invoke("latex_show", sessionArgs(sessionId));
            await finished;
        } catch (error) {
            if (active === session) throw error;
            await finished;
        } finally {
            release(session);
        }
    };
}

async function processRequest(request, editor, findMath, edit, persistent) {
    const {mode, data, sessionId} = request;
    if (mode === "render") {
        const settings = initialSettings(data, true);
        await loadRequest(editor, data, settings, findMath);
        await print(editor, data.source || "", false, sessionId);
    } else {
        await edit(request, persistent);
    }
}

// Open the reference engine once per WebView. Rendering a small representative
// note loads the equation fonts and first export paths before a real request.
async function warmEditor(editor, findMath) {
    const sample = {source: "Mengshee \\(\\frac{1}{2}\\)"};
    const settings = initialSettings(sample, true);
    try {
        await loadRequest(editor, sample, settings, findMath);
        await editor.exportBlock();
    } catch {
        // A speculative render is optional. A real request can retry it.
    }
    await editor.load({});
}

async function captureMathSessionState() {
    const math = window.MathJax;
    await math.startup.promise;
    const tex = math.startup.document.inputJax[0].parseOptions;
    // MathJax's TeX reset clears equation labels and counters. Its extension
    // tables also contain definitions that must be scoped to a single note.
    const maps = ["new-Command", "new-Delimiter", "new-Environment"].map(name => tex.handlers.retrieve(name)?.map);
    maps.push(tex.packageData.get("color")?.model?.userColors);
    if (maps.some(map => !(map instanceof Map)) || !math.whenReady || !math.texReset) {
        throw new Error("无法在预加载的编辑器中隔离 LaTeX 笔记。");
    }
    const baseline = await math.whenReady(() => maps.map(map => [...map]));
    return () => math.whenReady(() => {
        math.texReset(0);
        maps.forEach((map, index) => {
            map.clear();
            for (const [key, value] of baseline[index]) map.set(key, value);
        });
    });
}

async function serve(role, editor, findMath) {
    const edit = role === "edit" ? installEditor(editor, findMath) : undefined;
    await warmEditor(editor, findMath);
    const resetMath = await captureMathSessionState();
    await invoke("latex_ready");
    for (;;) {
        const request = await invoke("latex_next_request");
        if (!request) return;
        try {
            if (request.mode !== role) throw new Error("LaTeX 编辑器收到不匹配的会话。");
            await processRequest(request, editor, findMath, edit, true);
        } catch (error) {
            await invoke("latex_fail", {...sessionArgs(request.sessionId), error: message(error)});
        } finally {
            // The window is already hidden. Reset the model and transient
            // editor settings before accepting a second document.
            await editor.load({});
            await resetMath();
        }
    }
}

let initial;
window.mengsheeLatexClose = () => invoke("latex_cancel", sessionArgs(initial?.sessionId));
try {
    initial = await invoke("latex_request");
    await import("./document.js");
    const editor = window.Tormulaext;
    const findMath = finder();
    if (initial.mode === "warm") {
        await serve(initial.data.role, editor, findMath);
    } else {
        const edit = initial.mode === "edit" ? installEditor(editor, findMath) : undefined;
        await processRequest(initial, editor, findMath, edit, false);
    }
} catch (error) {
    await invoke("latex_fail", {...sessionArgs(initial?.sessionId), error: message(error)});
}

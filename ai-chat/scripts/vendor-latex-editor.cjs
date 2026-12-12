// SPDX-License-Identifier: GPL-2.0-or-later
"use strict";

const {execFileSync} = require("node:child_process");
const fs = require("node:fs");
const path = require("node:path");

const aiChat = path.resolve(__dirname, "..");
const target = path.join(aiChat, "src", "latex-editor");
const packageFile = require.resolve("vulgar-sdk/package.json");
const sdk = require(packageFile);
const assetCopier = path.resolve(path.dirname(packageFile), sdk.bin["vulgar-sdk-assets"]);

// Keep the SDK client and assets from the same installed package.
const work = fs.mkdtempSync(path.join(aiChat, ".latex-editor-"));
const staged = path.join(work, "next");
const previous = path.join(work, "previous");
try {
    execFileSync(process.execPath, [assetCopier, path.join(staged, "sdk"), "--math-fonts", "default"], {stdio: "inherit"});
    fs.copyFileSync(require.resolve("vulgar-sdk"), path.join(staged, "sdk-client.js"));
    for (const file of ["document.html", "mengshee-adapter.js", "mengshee-adapter.css", "latex-document.mjs"]) {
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
    fs.rmSync(work, {recursive: true, force: true});
}
// Remove the generated MathJax 3 copy so existing checkouts embed only the SDK's copy.
fs.rmSync(path.join(aiChat, "src", "vendor", "tex-svg.js"), {force: true});
console.log(`Staged Vulgar SDK ${sdk.version} in ${target}`);

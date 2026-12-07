#pragma once

#include <string>
#include <string_view>

namespace phone_web {
inline std::string pairingForm(unsigned pinDigits) {
    const auto digits = std::to_string(pinDigits);
    return "<section class=card><h2>Browser koppeln</h2>"
        "<p class=muted>Zertifikat pr&uuml;fen, bevor du den Code eingibst: Vergleiche die ersten 12 Hex-Zeichen "
        "des SHA-256-Fingerabdrucks in den Browser-Zertifikatdetails mit der Notch. "
        "Leerzeichen und Doppelpunkte ignorieren. Bei Abweichung oder fehlenden Details abbrechen.</p>"
        "<form><label for=pin>Kopplungscode aus NotchDock</label>"
        "<input id=pin class=pin inputmode=numeric autocomplete=off "
        "pattern='[0-9]{" + digits + "}' maxlength=" + digits + " required> <button>Koppeln</button>";
}

inline constexpr std::string_view pageStart = R"HTML(<!doctype html>
<html lang="de"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<title>Handy-Transfer | NotchDock</title>
<style>
  :root { color-scheme: dark; font: 16px/1.5 system-ui, sans-serif; color: #f5f5f5; background: #101113; }
  * { box-sizing: border-box; }
  [hidden] { display: none !important; }
  body { margin: 0; }
  main { width: 100%; max-width: 480px; margin: auto;
         padding: calc(24px + env(safe-area-inset-top)) max(16px, env(safe-area-inset-right))
                  calc(24px + env(safe-area-inset-bottom)) max(16px, env(safe-area-inset-left)); }
  header { margin: 0 4px 20px; }
  h1, h2, p { margin: 0; }
  h1 { font-size: 1.75rem; line-height: 1.2; letter-spacing: -.025em; }
  h2 { font-size: 1.125rem; line-height: 1.3; }
  header p { margin-top: 6px; }
  small, .muted, details { color: #b6bac1; }
  .card { padding: 18px; margin-bottom: 12px; background: #1b1d21; border: 1px solid #32353b; border-radius: 20px; }
  form { margin-top: 14px; }
  button, .download, .picker { font: inherit; font-weight: 650; color: inherit; cursor: pointer; touch-action: manipulation; }
  button, .download { min-height: 44px; padding: 10px 12px; border: 1px solid transparent; border-radius: 12px; }
  button { width: 100%; background: #f1f3f6; color: #17191c; }
  button:disabled { background: #35383f; color: #b6bac1; cursor: default; }
  button:enabled:active, .download:active, .picker:active { opacity: .8; }
  :focus-visible, .file-input:focus-visible + .picker { outline: 2px solid #b5ceff; outline-offset: 3px; }
  .file-input { position: absolute; width: 1px; height: 1px; padding: 0; margin: -1px;
                overflow: hidden; clip-path: inset(50%); white-space: nowrap; }
  .picker { min-height: 72px; display: flex; align-items: center; justify-content: center; gap: 9px;
            padding: 12px; text-align: center; border: 1px dashed #737983; border-radius: 14px; background: #25282e; }
  .file-input:disabled + .picker { opacity: .65; cursor: default; }
  .picker svg { flex: 0 0 24px; }
  .target { display: block; margin-top: 6px; overflow-wrap: anywhere; }
  .files { list-style: none; padding: 0; margin: 10px 0 0; }
  .file { display: flex; align-items: center; gap: 10px; padding: 8px 0; }
  .file + .file { border-top: 1px solid #373a40; }
  .file-info { flex: 1; min-width: 0; }
  .file-name { display: block; overflow-wrap: anywhere; }
  .file-size { display: block; font-size: .8125rem; }
  .download { flex: none; display: grid; place-items: center; background: #30343c; text-decoration: none; }
  .send { margin-top: 12px; }
  .progress, .banner { margin-top: 12px; }
  progress { display: block; width: 100%; height: 10px; margin-top: 6px; accent-color: #b5ceff; }
  .banner:not(:empty) { padding: 10px 12px; border-radius: 12px; background: #2a3241; color: #edf2ff; overflow-wrap: anywhere; }
  .banner[data-result="ok"] { background: #183629; color: #d7ffe8; }
  .banner[data-result="error"] { background: #49282c; color: #ffe2e6; }
  .empty { margin-top: 10px; }
  .pin { display: block; width: 100%; min-height: 48px; margin: 6px 0 12px; padding: 10px;
         font: inherit; color: inherit; background: #25282e; border: 1px solid #737983; border-radius: 12px; }
  .check, summary { min-height: 44px; display: flex; align-items: center; gap: 8px; cursor: pointer; }
  .check input { width: 20px; height: 20px; flex: none; }
  details { margin: 0 4px; font-size: .875rem; }
  details p { margin: 0 0 12px; }
</style></head><body><main>
<header><h1>Handy-Transfer</h1>)HTML";

inline constexpr std::string_view picker = R"HTML(<label class="picker" for="upload-files">
  <svg aria-hidden="true" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor"
       stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round">
    <path d="M12 16V4m-5 5 5-5 5 5M4 16v4h16v-4"/>
  </svg>
  Fotos oder Dateien ausw&auml;hlen
</label>
<ul class="files" id="selected-files" hidden></ul>
<button class="send" type="submit" disabled>Senden</button>
<div class="progress" hidden><label for="upload-progress"></label><progress id="upload-progress"></progress></div>
<p class="banner" role="status" aria-live="polite"></p>
</form></section>)HTML";

inline constexpr std::string_view uploadScript = R"JS(
const form = document.querySelector('#upload');
const input = form.querySelector('input');
const button = form.querySelector('button');
const list = form.querySelector('#selected-files');
const status = form.querySelector('[role=status]');
const progress = form.querySelector('progress');
const progressBox = progress.parentElement;
const progressLabel = progressBox.querySelector('label');
const sizes = ['B', 'KiB', 'MiB', 'GiB', 'TiB'];
const decimal = new Intl.NumberFormat('de', {maximumFractionDigits: 1});

function sizeLabel(bytes) {
    let unit = 0;
    while (bytes >= 1024 && unit < sizes.length - 1) { bytes /= 1024; ++unit; }
    return decimal.format(bytes) + ' ' + sizes[unit];
}

function renderSelection() {
    list.replaceChildren();
    for (const file of input.files) {
        const row = document.createElement('li');
        row.className = 'file';
        const info = document.createElement('span');
        info.className = 'file-info';
        const name = document.createElement('span');
        name.className = 'file-name';
        name.textContent = file.name;
        const size = document.createElement('small');
        size.className = 'file-size';
        size.textContent = sizeLabel(file.size);
        info.append(name, size);
        row.append(info);
        list.append(row);
    }
    list.hidden = input.files.length === 0;
    button.disabled = input.disabled || list.hidden;
}

function uploadFile(file) {
    return new Promise((resolve, reject) => {
        const xhr = new XMLHttpRequest();
        xhr.open('POST', form.dataset.upload);
        xhr.setRequestHeader('X-NotchDock-Filename', encodeURIComponent(file.name));
        xhr.upload.onprogress = event => {
            if (event.lengthComputable && event.total > 0) {
                progress.max = event.total;
                progress.value = event.loaded;
            }
        };
        xhr.upload.onload = () => { progressLabel.textContent = 'Warte auf den PC …'; };
        xhr.onload = () => resolve(xhr);
        xhr.onerror = xhr.onabort = reject;
        xhr.send(file);
    });
}

input.addEventListener('change', () => {
    status.textContent = '';
    renderSelection();
});

form.addEventListener('submit', async event => {
    event.preventDefault();
    if (input.disabled || !input.files.length) return;
    const files = Array.from(input.files);
    button.disabled = input.disabled = true;
    button.textContent = 'Wird gesendet …';
    status.textContent = '';
    progressBox.hidden = false;
    let sent = 0;
    const errors = [];
    try {
        for (const [index, file] of files.entries()) {
            progress.removeAttribute('value');
            progressLabel.textContent = 'Datei ' + (index + 1) + ' von ' + files.length;
            try {
                const result = await uploadFile(file);
                if (result.status >= 200 && result.status < 300) ++sent;
                else errors.push(file.name + ': ' + (result.responseText || 'Upload fehlgeschlagen.'));
            } catch {
                errors.push(file.name + ': Verbindung abgebrochen.');
            }
        }
        status.dataset.result = errors.length ? 'error' : 'ok';
        status.textContent = (sent === 1 ? '1 Datei gesendet.' : sent + ' Dateien gesendet.') +
            (errors.length ? ' ' + errors.join(' ') : '');
    } finally {
        progressBox.hidden = true;
        input.value = '';
        input.disabled = false;
        button.textContent = 'Senden';
        renderSelection();
    }
});
renderSelection();
)JS";
}

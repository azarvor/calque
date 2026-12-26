'use strict';

const canvas = document.getElementById('studio');
const loading = document.getElementById('loading');
const picker = document.getElementById('choose');
const credits = document.getElementById('credits');
const about = document.getElementById('about');
const field = document.getElementById('entry');
const compact = document.getElementById('compact');
const theme = document.getElementById('theme');
const language = document.getElementById('language');
let revision = -1;
const translations = new Map();
const english = 'en_US';
const bundled = new Set([english]);
const result = document.getElementById('result');
const paper = document.getElementById('paper');
const format = document.getElementById('format');
const narrow = matchMedia('(max-width: 720px) and (orientation: portrait)');
const context = canvas.getContext('2d', {alpha: false});
const themeKey = 'calque.theme';
const images = '.png,.jpg,.jpeg,.bmp,.gif,.tif,.tiff,.tga,.ico,.pbm,.pgm,.ppm,.pam,.pnm';
// Request numbers follow the enum in web/studio.c.
const formats = ['', images, images, '.pal', '.cq', '.cqs', images];
const imageFile = 1, batchFiles = 2, pasteImage = 7, pasteText = 8;
const copyImage = 9, copyText = 10, languageFile = 11;
// Keep paths and limits in sync with stream.h, language.h and studio.h.
const maxPathBytes = 4096, maxFileBytes = 268435456;
const maxLanguageBytes = 131072, maxBatch = 256;
const imports = new Set();
let loadRevision = 0;
const dirty = 1, busy = 2, light = 4, editing = 8, clickable = 16;
const edited = 32, overImage = 64, hasDrawing = 128, modal = 256;
let wasm, fs, studio, screenImage, rgba;
let selection = 0, serial = 0, requested = false, previous = -1;
const preview = 512, original = 1024;
let active = null, wheel = 0, full = false;

function closeStudio() {
    if (!studio)
        return;
    const handle = studio;
    studio = 0;
    wasm._cq_priv_web_close(handle);
    releaseImports();
}

function failed(error) {
    closeStudio();
    canvas.hidden = true;
    loading.hidden = false;
    document.getElementById('status').textContent =
        'Could not start Calque. Open the standalone version or serve ' +
        'the website over HTTP. ' + error.message;
}

async function resource(name) {
    if (window.calqueData) {
        const raw = atob(window.calqueData[name]);
        const data = new Uint8Array(raw.length);
        for (let i = 0; i < raw.length; ++i)
            data[i] = raw.charCodeAt(i);
        delete window.calqueData[name];
        return data;
    }
    const response = await fetch(name);
    if (!response.ok)
        throw new Error('Resource unavailable (' + name + ')');
    return new Uint8Array(await response.arrayBuffer());
}

function tr(key) {
    if (!translations.has(key)) {
        const value = wasm.ccall('cq_priv_web_translate', 'string',
            ['number', 'string'], [studio, key]);
        translations.set(key, value);
    }
    return translations.get(key);
}

function activeLanguage() {
    return wasm.UTF8ToString(wasm._cq_priv_web_language(studio));
}

function switchLanguage(code) {
    wasm.ccall('cq_priv_studio_language', 'number',
        ['number', 'string'], [studio, code]);
    schedule();
}

function syncLanguage() {
    const current = wasm._cq_priv_web_revision(studio);
    if (revision === current)
        return false;
    translations.clear();
    const code = tr('language.code');
    document.documentElement.lang = code.replace('_', '-');
    document.body.dataset.drop = tr('web.drop');
    for (const node of document.querySelectorAll('[data-i18n]'))
        node.textContent = tr(node.dataset.i18n);
    for (const node of document.querySelectorAll('[data-label]'))
        node.setAttribute('aria-label', tr(node.dataset.label));
    const name = activeLanguage();
    const builtIn = bundled.has(name);
    const custom = language.querySelector('[value=custom]');
    language.classList.toggle('regional', code.length > 3);
    custom.hidden = builtIn;
    custom.textContent = code === english ? '…' : document.documentElement.lang.toUpperCase();
    const file = name.slice(name.lastIndexOf('/') + 1);
    const description = tr('language.custom') + ' · ' + file;
    custom.setAttribute('aria-label', description);
    language.title = builtIn ? tr('language.name') : description;
    language.value = builtIn ? name : 'custom';
    revision = current;
    return true;
}

async function setupLanguage() {
    const index = fs.readFile('languages/index.txt', {encoding: 'utf8'});
    const custom = language.querySelector('[value=custom]');
    for (const row of index.split('\n')) {
        const [tag, name] = row.split('\t');
        if (!name || bundled.has(tag))
            continue;
        const label = tag.replace('_', '-');
        const option = new Option(label.toUpperCase(), tag);
        option.lang = label;
        option.title = name;
        option.setAttribute('aria-label', name);
        language.add(option, custom);
        bundled.add(tag);
    }

    const query = new URLSearchParams(location.search).get('lang');
    const code = query === 'en' || query === 'en-US' ? english : query;
    if (code && code !== english && bundled.has(code)) {
        switchLanguage(code);
    } else if (!window.calqueData && code && !bundled.has(code) &&
               /^[a-z]{2,3}([-_][A-Z]{2})?$/.test(code)) {
        const path = 'languages/' + code + '.lang';
        try {
            fs.writeFile(path, await resource(path));
        } catch {
            // The C loader reports missing files and leaves English active.
        }
        switchLanguage(code);
    }
    syncLanguage();
}

function textCall(method, text) {
    wasm.ccall(method, null, ['number', 'string'], [studio, text]);
}

function warning(reason) {
    textCall('cq_priv_alert', reason);
    schedule();
}

function dimensions() {
    if (!studio)
        return;
    const w = Math.max(1, innerWidth);
    const h = Math.max(1, innerHeight);
    const scale = Math.min(1, w / 800, h / 530);
    const width = Math.max(800, Math.min(3840, Math.round(w / scale)));
    const height = Math.max(530, Math.min(2160, Math.round(h / scale)));
    if (!screenImage || width !== canvas.width || height !== canvas.height) {
        // Prepare the browser buffer before committing the new C dimensions.
        let image;
        try {
            image = context.createImageData(width, height);
            if (wasm._cq_priv_resize(studio, width, height) < 0)
                throw new Error(tr('web.resize_error'));
        } catch (error) {
            if (!screenImage)
                throw error;
            warning(tr('web.resize_error'));
            return;
        }
        canvas.width = width;
        canvas.height = height;
        screenImage = image;
        rgba = new Uint32Array(screenImage.data.buffer);
    }
    const ratio = Math.min(w / width, h / height);
    canvas.style.width = Math.floor(width * ratio) + 'px';
    canvas.style.height = Math.floor(height * ratio) + 'px';
    schedule();
}

function draw() {
    const start = wasm._cq_priv_web_frame(studio) >>> 2;
    const pixels = wasm.HEAPU32;
    for (let i = 0; i < rgba.length; ++i) {
        const p = pixels[start + i];
        rgba[i] = (p & 0xff00ff00) | ((p & 255) << 16) | ((p >>> 16) & 255);
    }
    context.putImageData(screenImage, 0, 0);
}

function releaseImports() {
    for (const path of imports) {
        const used = studio && wasm.ccall('cq_priv_web_kept', 'number',
            ['number', 'string'], [studio, path]);
        if (used)
            continue;
        fs.unlink(path);
        fs.rmdir(path.slice(0, path.lastIndexOf('/')));
        imports.delete(path);
    }
}

function compactView(state) {
    const showing = !full && narrow.matches && Boolean(state & preview);
    about.hidden = Boolean(state & (hasDrawing | busy | modal));
    compact.hidden = !narrow.matches || (about.hidden && !showing);
    canvas.hidden = !compact.hidden;
    compact.classList.toggle('showing', showing);
    document.getElementById('start').hidden = showing;
    result.hidden = !showing;
    if (!showing)
        return;
    const [x, y, w, h] = [0, 1, 2, 3].map(i => wasm._cq_priv_web_paper(studio, i));
    if (paper.width !== w || paper.height !== h) {
        paper.width = w;
        paper.height = h;
    }
    const source = Boolean(state & original);
    paper.getContext('2d').drawImage(canvas, x, y, w, h, 0, 0, w, h);
    paper.setAttribute('aria-label', source ? tr('web.original_view') : tr('web.vector_view'));
    document.getElementById('source').setAttribute('aria-pressed', String(source));
    document.getElementById('vector').setAttribute('aria-pressed', String(!source));
}

function frame() {
    requested = false;
    if (!studio)
        return;
    let state = wasm._cq_priv_web_state(studio);
    const running = state & busy;
    if (running) {
        const deadline = performance.now() + 12;
        for (let i = 0; i < 2048 && (state & busy); ++i) {
            wasm._cq_priv_advance(studio);
            state = wasm._cq_priv_web_state(studio);
            if (performance.now() >= deadline)
                break;
        }
    }
    if (state & dirty) {
        draw();
        state = wasm._cq_priv_web_state(studio);
    }
    const translated = syncLanguage();
    if (translated || previous === -1 || ((state ^ previous) & light)) {
        const day = Boolean(state & light);
        document.body.classList.toggle('light', day);
        theme.textContent = day ? tr('web.dark') : tr('web.light');
        if (previous !== -1 && ((state ^ previous) & light)) {
            try {
                localStorage.setItem(themeKey, day ? 'light' : 'dark');
            } catch {
                // Storage may be disabled. Keep the theme for this page only.
            }
        }
    }
    compactView(state);
    if (translated || previous === -1 || ((state ^ previous) & hasDrawing))
        document.title = state & hasDrawing ? tr('web.editor') : tr('web.title');
    canvas.style.cursor = state & clickable ? 'pointer' :
        (state & overImage ? 'crosshair' : 'default');
    if (state & (busy | dirty))
        schedule();
    if (running && !(state & busy)) {
        releaseImports();
        download();
    }
    previous = state;
}

function download() {
    try {
        calqueDownload(fs, tr('web.zip_limit'));
    } catch (error) {
        warning(tr('web.download_error') + ' ' + error.message);
    }
}

function schedule() {
    if (studio && !requested) {
        requested = true;
        requestAnimationFrame(frame);
    }
}

// Check the entire selection before reading the first file. Include the
// directory and NUL in the C path budget, even for multibyte names.
function prepareFiles(files, kind) {
    if (files.length > maxBatch)
        throw new Error(tr('web.batch_limit'));
    const utf8 = new TextEncoder();
    return files.map(file => {
        const catalog = kind === languageFile || /\.lang$/i.test(file.name);
        const limit = catalog ? maxLanguageBytes : maxFileBytes;
        if (!Number.isSafeInteger(file.size) || file.size < 0 || file.size > limit)
            throw new Error(tr('web.file_limit'));
        const name = file.name.replace(/[\\/\x00-\x1f]/g, '_');
        const folder = '/imports/' + (++serial);
        const path = folder + '/' + name;
        if (!name || name === '.' || name === '..' || path.length >= maxPathBytes ||
            utf8.encode(path).length >= maxPathBytes)
            throw new Error(tr('web.invalid_name'));
        return {file, folder, path};
    });
}

function storeImport(folder, path, data) {
    fs.mkdir(folder);
    try {
        fs.writeFile(path, data, {canOwn: true});
        imports.add(path);
    } catch (error) {
        // A failed write can leave a partial file in this new directory.
        if (fs.analyzePath(path).exists)
            fs.unlink(path);
        fs.rmdir(folder);
        throw error;
    }
}

async function loadFiles(files, kind) {
    if (!studio || !files.length)
        return;
    const request = ++loadRevision;
    try {
        const entries = prepareFiles(files, kind);
        for (const {file, folder, path} of entries) {
            const data = new Uint8Array(await file.arrayBuffer());
            // Only the most recent selection can still publish pending files.
            if (!studio || request !== loadRevision)
                return;
            if (data.byteLength !== file.size)
                throw new Error(tr('web.file_limit'));
            storeImport(folder, path, data);
            wasm.ccall('cq_priv_web_load', null, ['number', 'string', 'number'],
                [studio, path, files.length > 1 ? batchFiles : kind]);
        }
    } catch (error) {
        if (studio && request === loadRevision)
            warning(tr('web.open_error') + ' ' + error.message);
    } finally {
        releaseImports();
        schedule();
    }
}

async function paste() {
    try {
        const entries = await navigator.clipboard.read();
        for (const item of entries) {
            const type = item.types.find(t => t === 'image/png' || t === 'image/jpeg');
            if (type) {
                const picture = await item.getType(type);
                await loadFiles([new File([picture], 'Clipboard.png')], pasteImage);
                return;
            }
        }
        if (studio)
            warning(tr('web.no_image'));
    } catch {
        if (studio)
            warning(tr('web.paste_hint'));
    }
}

async function clipboard(kind) {
    try {
        if (kind === pasteImage) {
            await paste();
        } else if (kind === pasteText) {
            const text = await navigator.clipboard.readText();
            if (studio && (wasm._cq_priv_web_state(studio) & editing))
                textCall('cq_priv_input', text.slice(0, 4096));
        } else if (kind === copyImage) {
            if (wasm._cq_priv_web_copy(studio) === 0) {
                let png;
                try {
                    png = new Blob([fs.readFile('/copy.png')], {type: 'image/png'});
                } finally {
                    fs.unlink('/copy.png');
                }
                await navigator.clipboard.write([new ClipboardItem({'image/png': png})]);
            }
        } else if (kind === copyText) {
            const text = wasm.UTF8ToString(wasm._cq_priv_web_text(studio));
            await navigator.clipboard.writeText(text);
        }
    } catch {
        if (studio)
            warning(tr('web.clipboard_error'));
    }
    schedule();
}

function choose(kind) {
    selection = kind;
    picker.accept = kind === languageFile ? '.lang' : formats[kind];
    picker.multiple = kind === batchFiles;
    picker.value = '';
    picker.click();
}

function action() {
    const kind = wasm._cq_priv_web_request(studio);
    if ((kind && kind < formats.length) || kind === languageFile) {
        choose(kind);
    } else if (kind) {
        clipboard(kind);
    }
    const state = wasm._cq_priv_web_state(studio);
    if (!(state & busy))
        download();
    if (state & editing) {
        field.focus({preventScroll: true});
    } else if (document.activeElement === field) {
        canvas.focus({preventScroll: true});
    }
    schedule();
}

function coordinates(event) {
    const rect = canvas.getBoundingClientRect();
    if (!rect.width || !rect.height)
        return [-1, -1];
    const x = Math.floor((event.clientX - rect.left) * canvas.width / rect.width);
    const y = Math.floor((event.clientY - rect.top) * canvas.height / rect.height);
    return [x, y];
}

function pointerEvents() {
    canvas.oncontextmenu = event => event.preventDefault();
    canvas.onpointerdown = event => {
        if (active || event.button < 0 || event.button > 2)
            return;
        const [x, y] = coordinates(event);
        active = {id: event.pointerId, button: event.button + 1};
        canvas.setPointerCapture(active.id);
        canvas.focus({preventScroll: true});
        wasm._cq_priv_press(studio, x, y, active.button, Number(event.altKey));
        schedule();
        event.preventDefault();
    };
    canvas.onpointermove = event => {
        if (active && event.pointerId !== active.id)
            return;
        const [x, y] = coordinates(event);
        wasm._cq_priv_move(studio, x, y);
        schedule();
    };
    canvas.onpointerleave = () => {
        if (!active) {
            wasm._cq_priv_move(studio, -1, -1);
            schedule();
        }
    };
    canvas.onpointerup = event => {
        if (!active || active.id !== event.pointerId)
            return;
        const [x, y] = coordinates(event);
        wasm._cq_priv_release(studio, x, y, active.button);
        active = null;
        action();
    };
    canvas.onlostpointercapture = event => {
        if (active && active.id === event.pointerId) {
            wasm._cq_priv_release(studio, -1, -1, active.button);
            active = null;
            schedule();
        }
    };
    canvas.addEventListener('wheel', event => {
        if (event.ctrlKey)
            return;
        event.preventDefault();
        const [x, y] = coordinates(event);
        const unit = event.deltaMode === 1 ? 32 : event.deltaMode === 2 ? 500 : 1;
        wheel -= unit * event.deltaY;
        const steps = Math.trunc(wheel / 80);
        if (steps) {
            wasm._cq_priv_scroll(studio, x, y, steps, Number(event.shiftKey));
            wheel -= 80 * steps;
            schedule();
        }
    }, {passive: false});
}

function keys() {
    const code = {
        Backspace: 8, Tab: 9, Enter: 13, Escape: 27, Delete: 127,
        ArrowLeft: 256, ArrowRight: 257, ArrowUp: 258, ArrowDown: 259,
        Home: 260, End: 261, F1: 262, PageUp: 263, PageDown: 264
    };
    window.addEventListener('keydown', event => {
        if (credits.open || event.isComposing || event.altKey || event.target === picker)
            return;
        if (event.target === format || event.target === language)
            return;
        if (event.key === 'Tab' && (!about.hidden || !compact.hidden))
            return;
        if (event.target instanceof HTMLButtonElement &&
            (event.key === 'Enter' || event.key === ' '))
            return;
        const ctrl = event.ctrlKey || event.metaKey;
        const key = event.key.toLowerCase();
        if (ctrl && (key === 'v' || !'acdobestyzh+-0'.includes(key)))
            return;
        if (!ctrl && event.key.length === 1 && (wasm._cq_priv_web_state(studio) & editing))
            return;
        const value = code[event.key] || (key.length === 1 ? key.charCodeAt(0) : 0);
        if (!value)
            return;
        event.preventDefault();
        wasm._cq_priv_key(studio, value, Number(ctrl), Number(event.shiftKey));
        action();
    });
    field.addEventListener('input', event => {
        if (!event.isComposing && field.value) {
            textCall('cq_priv_input', field.value.slice(0, 4096));
            field.value = '';
            schedule();
        }
    });
    window.addEventListener('paste', event => {
        event.preventDefault();
        if (wasm._cq_priv_web_state(studio) & editing) {
            textCall('cq_priv_input', event.clipboardData.getData('text').slice(0, 4096));
            schedule();
        } else if (event.clipboardData.files.length) {
            const changed = wasm._cq_priv_web_state(studio) & edited;
            loadFiles([...event.clipboardData.files], changed ? imageFile : pasteImage);
        } else {
            warning(tr('web.copy_hint'));
        }
    });
}

function compactActions(tiger) {
    language.onchange = () => {
        const code = language.value;
        const current = activeLanguage();
        language.value = bundled.has(current) ? current : 'custom';
        if (code === 'load')
            choose(languageFile);
        else
            switchLanguage(code);
    };
    document.getElementById('icon').src = document.getElementById('brand').href;
    const picture = document.getElementById('tiger');
    const url = URL.createObjectURL(new Blob([tiger], {type: 'image/png'}));
    picture.onload = picture.onerror = () => URL.revokeObjectURL(url);
    picture.src = url;
    document.getElementById('full').onclick = () => {
        full = true;
        compact.hidden = true;
        canvas.hidden = false;
        canvas.focus({preventScroll: true});
        schedule();
    };
    document.getElementById('download').onclick = () => {
        wasm._cq_priv_web_export(studio, format.selectedIndex);
        action();
    };
    for (const button of compact.querySelectorAll('button[data-view]')) {
        button.onclick = () => {
            wasm._cq_priv_key(studio, button.dataset.view.charCodeAt(0), 0, 0);
            action();
        };
    }
    for (const button of compact.querySelectorAll('button[data-key]')) {
        button.onclick = () => {
            wasm._cq_priv_key(studio, button.dataset.key.charCodeAt(0), 1, 0);
            action();
        };
    }
}

function handlers() {
    about.onclick = () => credits.showModal();
    credits.onclose = () => canvas.focus({preventScroll: true});
    picker.onchange = () => loadFiles([...picker.files], selection);
    window.addEventListener('dragover', event => {
        event.preventDefault();
        document.body.classList.add('over');
    });
    window.addEventListener('dragleave', event => {
        if (!event.relatedTarget)
            document.body.classList.remove('over');
    });
    window.addEventListener('drop', event => {
        event.preventDefault();
        document.body.classList.remove('over');
        loadFiles([...event.dataTransfer.files], imageFile);
    });
    window.addEventListener('resize', dimensions);
    window.addEventListener('beforeunload', event => {
        if (studio && (wasm._cq_priv_web_state(studio) & edited))
            event.preventDefault();
    });
    window.addEventListener('pagehide', event => {
        if (!event.persisted)
            closeStudio();
    });
    keys();
    pointerEvents();
}

async function main() {
    const options = window.calqueData ? {wasmBinary: await resource('calque.wasm')} : {};
    const [instance, regular, bold, tiger] = await Promise.all([
        CalqueModule(options), resource('fonts/Lato-Medium.ttf'),
        resource('fonts/Lato-Bold.ttf'), resource('tiger.png')
    ]);
    wasm = instance;
    fs = wasm.FS;
    const fonts = '/usr/share/fonts/truetype/lato/';
    fs.mkdirTree(fonts);
    fs.writeFile(fonts + 'Lato-Medium.ttf', regular);
    fs.writeFile(fonts + 'Lato-Bold.ttf', bold);
    fs.mkdir('/imports');
    fs.mkdirTree('/exports');
    fs.chdir('/exports');
    fs.mkdir('examples');
    fs.writeFile('examples/tiger.png', tiger);
    let day = false;
    try {
        day = localStorage.getItem(themeKey) === 'light';
    } catch {
        // Storage is optional. Start with the dark theme.
    }
    studio = wasm._cq_priv_web_open(Number(day));
    if (!studio)
        throw new Error('Not enough memory.');
    await setupLanguage();
    dimensions();
    compactActions(tiger);
    handlers();
    canvas.hidden = false;
    loading.hidden = true;
    canvas.focus({preventScroll: true});
}

main().catch(failed);

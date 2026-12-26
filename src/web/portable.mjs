import {closeSync, openSync, readFileSync, renameSync, unlinkSync, writeFileSync} from 'node:fs';
import {join} from 'node:path';

const [, , folder, output] = process.argv;
if (!folder || !output)
    throw new Error('Usage: node portable.mjs <web directory> <output.html>');

const read = name => readFileSync(join(folder, name));
const assets = {};
const names = ['calque.wasm', 'tiger.png', 'fonts/Lato-Medium.ttf',
    'fonts/Lato-Bold.ttf'];
for (const name of names)
    assets[name] = read(name).toString('base64');

let page = read('index.html').toString('utf8');
function embed(pattern, replacement) {
    const next = page.replace(pattern, replacement);
    if (next === page)
        throw new Error('Missing HTML template element for ' + pattern);
    page = next;
}

const links = {
    'tiger-original.svg': 'image/svg+xml',
    'tiger-1920.png': 'image/png',
    'languages/en_US.lang': 'text/plain',
    'Licenses.txt': 'text/plain',
    'calque.ico': 'image/x-icon'
};
for (const [name, mime] of Object.entries(links)) {
    const url = 'data:' + mime + ';base64,' + read(name).toString('base64');
    embed('href="' + name + '"', () => 'href="' + url + '"');
}
const data = '<script>window.calqueData=' + JSON.stringify(assets) + ';</script>';
embed(/<body[^>]*>/, tag => tag + '\n  ' + data);
for (const script of ['calque.js', 'downloads.js', 'studio.js']) {
    const source = read(script).toString('utf8').replace(/<\/script/gi, '<\\/script');
    const tag = '<script src="' + script + '"></script>';
    embed(tag, () => '<script>\n' + source + '\n</script>');
}

// Keep the previous page usable if assembly, writing or closing fails.
const temporary = output + '.tmp-' + process.pid;
const fd = openSync(temporary, 'wx');
try {
    try {
        writeFileSync(fd, page);
    } finally {
        closeSync(fd);
    }
    renameSync(temporary, output);
} catch (error) {
    try {
        unlinkSync(temporary);
    } catch (cleanup) {
        console.error('Could not remove temporary file', cleanup);
    }
    throw error;
}

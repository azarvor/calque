// Validate on the dispatch runner. Only edit disposable build checkouts.
import {readFileSync, readdirSync, writeFileSync} from 'node:fs';

const [, , input = '', mode] = process.argv;
const version = input.replace(/^v/, '');
const parts = version.split('.');
// Each component must also fit a Windows VERSIONINFO word.
if (parts.length !== 3 || parts.some(part =>
    !/^(0|[1-9][0-9]{0,4})$/.test(part) || Number(part) > 65535)) {
    console.error('Use a version like 1.2.3 or v1.2.3 (each number 0 to 65535).');
    process.exit(1);
}
if (mode === undefined) {
    console.log(version);
    process.exit(0);
}
if (mode !== '--apply')
    throw new Error('Expected --apply to set the release version.');

function update(file, replacements) {
    let source = readFileSync(file, 'utf8');
    for (const [pattern, text] of replacements) {
        if (!pattern.test(source))
            throw new Error('Missing version field in ' + file);
        source = source.replace(pattern, text);
    }
    writeFileSync(file, source);
}

const product = 'Calque ' + version;
const intro = [/Calque [0-9.]+(?= +)/, product];
update('src/app/cli.c', [[/Calque [0-9.]+(?=")/, product]]);
update('src/app/messages.c', [intro]);
update('src/languages/en_US.lang', [intro]);
for (const name of readdirSync('src/languages')) {
    if (name === 'en_US.lang' || !name.endsWith('.lang'))
        continue;
    const file = 'src/languages/' + name;
    const source = readFileSync(file, 'utf8');
    const line = /^( *cli\.intro *= *Calque )[0-9.]+(?= )/m;
    if (line.test(source))
        writeFileSync(file, source.replace(line, (_, prefix) => prefix + version));
}

const numbers = parts.join(',') + ',0';
update('src/assets/calque.rc', [
    [/^FILEVERSION .+/m, 'FILEVERSION ' + numbers],
    [/^PRODUCTVERSION .+/m, 'PRODUCTVERSION ' + numbers],
    [/"FileVersion", "[0-9.]+"/, '"FileVersion", "' + version + '"'],
    [/"ProductVersion", "[0-9.]+"/, '"ProductVersion", "' + version + '"']
]);
update('src/assets/calque.manifest', [
    [/name="Calque\.Studio" version="[0-9.]+"/,
        'name="Calque.Studio" version="' + version + '.0"']
]);
const setVersion = (_, prefix) => prefix + version;
update('src/assets/info.plist', [
    [/(<key>CFBundleShortVersionString<\/key>\s*<string>)[0-9.]+/, setVersion],
    [/(<key>CFBundleVersion<\/key>\s*<string>)[0-9.]+/, setVersion]
]);
update('src/web/index.html', [
    [/<meta charset="utf-8">(?:\s*<meta name="application-version" content="[0-9.]+">)?/,
        '<meta charset="utf-8">\n  <meta name="application-version" content="' +
        version + '">']
]);

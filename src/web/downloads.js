'use strict';

// Classic ZIP stores UTF-8 name lengths and entry counts in 16 bits, and
// offsets and sizes in 32 bits. Check the whole directory before reading
// the payloads or writing a header. Each file in MEMFS is stable for the
// duration of this synchronous call.
function calqueArchive(fs, files, limitError) {
    if (files.length >= 0xffff)
        throw new Error(limitError);
    const encoder = new TextEncoder();
    let remaining = 0xffffffff - 22;
    const entries = files.map(({name, size}) => {
        if (!name || name.length > 0xffff || !Number.isSafeInteger(size) || size < 0)
            throw new Error(limitError);
        const label = encoder.encode(name);
        const headers = 30 + 46 + 2 * label.length;
        if (label.length > 0xffff || size > remaining - headers)
            throw new Error(limitError);
        remaining -= headers + size;
        return {name, label, size};
    });

    const table = new Uint32Array(256);
    for (let i = 0; i < table.length; ++i) {
        let v = i;
        for (let k = 0; k < 8; ++k)
            v = (v >>> 1) ^ ((v & 1) ? 0xedb88320 : 0);
        table[i] = v;
    }
    const parts = [];
    const directory = [];
    let offset = 0;
    let length = 0;
    for (const {name, label, size} of entries) {
        const bytes = fs.readFile(name);
        if (bytes.length !== size)
            throw new Error(limitError);
        let crc = -1;
        for (let i = 0; i < size; ++i)
            crc = (crc >>> 8) ^ table[(crc ^ bytes[i]) & 255];

        const local = new DataView(new ArrayBuffer(30));
        local.setUint32(0, 0x04034b50, true);
        local.setUint16(4, 20, true);
        local.setUint16(6, 0x800, true);
        local.setUint16(12, 33, true);
        local.setUint32(14, ~crc, true);
        local.setUint32(18, size, true);
        local.setUint32(22, size, true);
        local.setUint16(26, label.length, true);
        const index = new DataView(new ArrayBuffer(46));
        index.setUint32(0, 0x02014b50, true);
        index.setUint16(4, 20, true);
        new Uint8Array(index.buffer, 6, 26).set(new Uint8Array(local.buffer, 4));
        index.setUint32(42, offset, true);
        parts.push(local, label, bytes);
        directory.push(index, label);
        offset += 30 + label.length + size;
        length += 46 + label.length;
    }
    const end = new DataView(new ArrayBuffer(22));
    end.setUint32(0, 0x06054b50, true);
    end.setUint16(8, entries.length, true);
    end.setUint16(10, entries.length, true);
    end.setUint32(12, length, true);
    end.setUint32(16, offset, true);
    return new Blob([...parts, ...directory, end], {type: 'application/zip'});
}

function calqueDownload(fs, limitError) {
    const files = [];
    for (const name of fs.readdir('.')) {
        if (name === '.' || name === '..')
            continue;
        const {mode, size} = fs.stat(name);
        if (fs.isFile(mode))
            files.push({name, size});
    }
    if (!files.length)
        return;

    const types = {
        png: 'image/png', jpg: 'image/jpeg', svg: 'image/svg+xml',
        pdf: 'application/pdf', tiff: 'image/tiff', bmp: 'image/bmp'
    };
    const link = document.getElementById('save');
    let blob;
    if (files.length === 1) {
        const {name} = files[0];
        const type = types[name.split('.').pop().toLowerCase()];
        blob = new Blob([fs.readFile(name)], {type: type || 'application/octet-stream'});
        link.download = name;
    } else {
        blob = calqueArchive(fs, files, limitError);
        link.download = 'Calque.zip';
    }
    const url = URL.createObjectURL(blob);
    try {
        link.href = url;
        link.click();
    } finally {
        link.removeAttribute('href');
        // Browsers can start reading the URL after click() returns.
        setTimeout(() => URL.revokeObjectURL(url), 30000);
    }
    for (const {name} of files)
        fs.unlink(name);
}

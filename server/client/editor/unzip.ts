// A minimal ZIP reader for project imports: stored and deflated entries (the editor's own export is stored; a
// zip repacked by another tool usually deflates), UTF-8 names, CRC-32 checked. No ZIP64, no encryption.

import { crc32 } from "./crc32.js";

export interface ZipEntry {
    path: string;
    data: Uint8Array;
}

export class ZipError extends Error {
    constructor(message: string) {
        super(message);
        this.name = "ZipError";
    }
}

async function inflateRaw(raw: Uint8Array): Promise<Uint8Array> {
    const stream = new Blob([raw.slice()]).stream().pipeThrough(new DecompressionStream("deflate-raw"));
    return new Uint8Array(await new Response(stream).arrayBuffer());
}

export async function readZip(bytes: Uint8Array): Promise<ZipEntry[]> {
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    // The end of central directory record: in the last 22 bytes plus at most a 64 KiB comment.
    let end = -1;
    for (let i = bytes.length - 22; i >= Math.max(0, bytes.length - 22 - 0xffff); --i) {
        if (view.getUint32(i, true) === 0x06054b50) {
            end = i;
            break;
        }
    }
    if (end < 0) throw new ZipError("This is not a zip file.");
    const count = view.getUint16(end + 10, true);
    let offset = view.getUint32(end + 16, true);
    if (count === 0xffff || offset === 0xffffffff) throw new ZipError("ZIP64 archives are not supported.");
    const decoder = new TextDecoder();
    const entries: ZipEntry[] = [];
    for (let i = 0; i < count; ++i) {
        if (offset + 46 > bytes.length || view.getUint32(offset, true) !== 0x02014b50) throw new ZipError("The zip file is damaged.");
        const flags = view.getUint16(offset + 8, true);
        const method = view.getUint16(offset + 10, true);
        const crc = view.getUint32(offset + 16, true);
        const compressedSize = view.getUint32(offset + 20, true);
        const size = view.getUint32(offset + 24, true);
        const nameLength = view.getUint16(offset + 28, true);
        const extraLength = view.getUint16(offset + 30, true);
        const commentLength = view.getUint16(offset + 32, true);
        const local = view.getUint32(offset + 42, true);
        const name = decoder.decode(bytes.subarray(offset + 46, offset + 46 + nameLength)).replace(/\\/g, "/");
        offset += 46 + nameLength + extraLength + commentLength;
        if (name.endsWith("/")) continue; // a folder entry
        if (flags & 1) throw new ZipError(`${name}: encrypted entries are not supported.`);
        if (local + 30 > bytes.length || view.getUint32(local, true) !== 0x04034b50) throw new ZipError("The zip file is damaged.");
        const start = local + 30 + view.getUint16(local + 26, true) + view.getUint16(local + 28, true);
        const raw = bytes.subarray(start, start + compressedSize);
        if (raw.length !== compressedSize) throw new ZipError(`${name}: the zip file is cut short.`);
        let data: Uint8Array;
        if (method === 0) data = raw.slice();
        else if (method === 8) {
            try {
                data = await inflateRaw(raw);
            } catch {
                throw new ZipError(`${name}: the file is damaged (it cannot be decompressed).`);
            }
        }
        else throw new ZipError(`${name}: compression method ${method} is not supported.`);
        if (data.length !== size || crc32(data) !== crc) throw new ZipError(`${name}: the file is damaged (size or checksum).`);
        entries.push({ path: name, data });
    }
    return entries;
}

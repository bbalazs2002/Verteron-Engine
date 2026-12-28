// argon2id password hashes in PHC string format, using Node's built-in argon2 (node:crypto, Node >= 24.7).
// Parameters: OWASP's minimum recommendation (19 MiB, 2 passes, 1 lane), which also keeps a login cheap on a
// small server. Stored parameters are read back, so they can be raised later without invalidating hashes.

import { argon2, randomBytes, timingSafeEqual } from "node:crypto";

export interface Argon2Params {
    memoryKiB: number;
    passes: number;
    parallelism: number;
}

export const DEFAULT_ARGON2: Argon2Params = { memoryKiB: 19456, passes: 2, parallelism: 1 };
const TAG_LENGTH = 32;

function derive(password: string, salt: Buffer, params: Argon2Params): Promise<Buffer> {
    return new Promise((resolve, reject) => {
        argon2(
            "argon2id",
            {
                message: Buffer.from(password, "utf8"),
                nonce: salt,
                parallelism: params.parallelism,
                tagLength: TAG_LENGTH,
                memory: params.memoryKiB,
                passes: params.passes,
            },
            (error, key) => (error ? reject(error) : resolve(Buffer.from(key))),
        );
    });
}

const b64 = (data: Buffer): string => data.toString("base64").replace(/=+$/, "");

export async function hashPassword(password: string, params: Argon2Params = DEFAULT_ARGON2): Promise<string> {
    const salt = randomBytes(16);
    const key = await derive(password, salt, params);
    return `$argon2id$v=19$m=${params.memoryKiB},t=${params.passes},p=${params.parallelism}$${b64(salt)}$${b64(key)}`;
}

const PHC = /^\$argon2id\$v=19\$m=(\d+),t=(\d+),p=(\d+)\$([A-Za-z0-9+/]+)\$([A-Za-z0-9+/]+)$/;

export async function verifyPassword(password: string, encoded: string): Promise<boolean> {
    const match = PHC.exec(encoded);
    if (!match) return false;
    const params: Argon2Params = { memoryKiB: Number(match[1]), passes: Number(match[2]), parallelism: Number(match[3]) };
    const salt = Buffer.from(match[4] ?? "", "base64");
    const expected = Buffer.from(match[5] ?? "", "base64");
    if (expected.length !== TAG_LENGTH) return false;
    const actual = await derive(password, salt, params);
    return timingSafeEqual(actual, expected);
}

// Constant work for unknown accounts, so response times do not reveal which emails are registered.
let dummyHash: Promise<string> | null = null;
export async function burnPasswordCheck(password: string): Promise<void> {
    dummyHash ??= hashPassword("verteron-dummy-password");
    await verifyPassword(password, await dummyHash);
}

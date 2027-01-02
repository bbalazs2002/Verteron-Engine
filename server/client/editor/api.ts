// The app service's JSON API (server/src/routes/api.ts) with the session's CSRF token.

export class ApiError extends Error {
    constructor(readonly status: number, message: string, readonly code: string, readonly details?: unknown) {
        super(message);
        this.name = "ApiError";
    }
}

export class Api {
    // `userId`: whose page this is, when the page can outlive its session (the editor).
    constructor(private readonly base: string, private csrf: string, private readonly userId: string | null = null) {}

    json<T>(method: string, path: string, body?: unknown): Promise<T> {
        return this.withSession(() => this.send<T>(method, path, body));
    }

    private async send<T>(method: string, path: string, body?: unknown): Promise<T> {
        let response: Response;
        try {
            response = await fetch(this.base + path, {
                method,
                credentials: "same-origin",
                headers: {
                    ...(body !== undefined ? { "content-type": "application/json" } : {}),
                    "x-csrf-token": this.csrf,
                },
                body: body !== undefined ? JSON.stringify(body) : undefined,
            });
        } catch {
            throw new ApiError(0, "The server cannot be reached. Check the connection.", "network");
        }
        return this.parse<T>(response);
    }

    async bytes(path: string): Promise<Uint8Array> {
        let response: Response;
        try {
            response = await fetch(this.base + path, { credentials: "same-origin" });
        } catch {
            throw new ApiError(0, "The server cannot be reached. Check the connection.", "network");
        }
        if (!response.ok) await this.parse(response);
        return new Uint8Array(await response.arrayBuffer());
    }

    // PUT of raw bytes with upload progress (XMLHttpRequest: fetch has no upload progress events).
    putBytes<T>(path: string, data: Uint8Array, onProgress?: (loaded: number) => void): Promise<T> {
        return this.withSession(() => this.sendBytes<T>(path, data, onProgress));
    }

    private sendBytes<T>(path: string, data: Uint8Array, onProgress?: (loaded: number) => void): Promise<T> {
        return new Promise((resolve, reject) => {
            const xhr = new XMLHttpRequest();
            xhr.open("PUT", this.base + path);
            xhr.setRequestHeader("content-type", "application/octet-stream");
            xhr.setRequestHeader("x-csrf-token", this.csrf);
            if (onProgress) xhr.upload.onprogress = (event) => onProgress(event.loaded);
            xhr.onerror = () => reject(new ApiError(0, "The upload was interrupted. Check the connection.", "network"));
            xhr.onload = () => {
                let body: { error?: string; code?: string; details?: unknown } = {};
                try {
                    body = xhr.responseText ? JSON.parse(xhr.responseText) : {};
                } catch {
                    body = {};
                }
                if (xhr.status >= 200 && xhr.status < 300) resolve(body as T);
                else reject(new ApiError(xhr.status, body.error ?? `HTTP ${xhr.status}`, body.code ?? "error", body.details));
            };
            xhr.send(data as Uint8Array<ArrayBuffer>);
        });
    }

    // After a sign-in in another tab the session, and with it the CSRF token, is a new one: the request is sent once
    // more with the new token, if it is still the same person.
    private async withSession<T>(request: () => Promise<T>): Promise<T> {
        try {
            return await request();
        } catch (error) {
            if (!(error instanceof ApiError) || error.code !== "csrf" || this.userId === null) throw error;
            const me = await this.send<{ id: string; csrfToken: string }>("GET", "/me");
            if (me.id !== this.userId) throw new ApiError(403, "Another account is signed in now. Sign in with the account of this project, then retry.", "other_account");
            this.csrf = me.csrfToken;
            return request();
        }
    }

    private async parse<T>(response: Response): Promise<T> {
        if (response.status === 204) return undefined as T;
        let body: unknown = null;
        try {
            body = await response.json();
        } catch {
            body = null;
        }
        if (!response.ok) {
            const error = (body ?? {}) as { error?: string; code?: string; details?: unknown };
            if (response.status === 401) {
                throw new ApiError(401, "The session expired. Sign in again in another tab, then retry.", "unauthenticated");
            }
            throw new ApiError(response.status, error.error ?? `HTTP ${response.status}`, error.code ?? "error", error.details);
        }
        return body as T;
    }
}

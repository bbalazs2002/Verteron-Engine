// Errors that map to HTTP responses (status + message for the client).

export class HttpError extends Error {
    constructor(readonly status: number, message: string, readonly code: string = "error", readonly details?: unknown) {
        super(message);
        this.name = "HttpError";
    }
}

export const notFound = (what: string): HttpError => new HttpError(404, `${what} not found`, "not_found");
export const badRequest = (message: string, details?: unknown): HttpError => new HttpError(400, message, "bad_request", details);

// The little of the browser that client code under test mentions and Node.js lacks (the client has its own type check).
declare class XMLHttpRequest {
    readonly status: number;
    readonly responseText: string;
    readonly upload: { onprogress: ((event: { loaded: number }) => void) | null };
    onload: (() => void) | null;
    onerror: (() => void) | null;
    open(method: string, url: string): void;
    setRequestHeader(name: string, value: string): void;
    send(body: Uint8Array): void;
}

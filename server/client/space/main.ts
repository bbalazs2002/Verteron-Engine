// The moving parts of every page: the backdrop, the way content appears, and the visitor's choice to stop
// it all. Content never depends on this script: without it everything is simply there.

import { SpaceRenderer, type Frame } from "./renderer.js";

const MOTION_KEY = "verteron.motion";
const WARP_KEY = "verteron.warped";
const WARP_SECONDS = 1.5;
const SLOW_FRAME_MS = 45;

function stored(storage: () => Storage, key: string): string | null {
    try { return storage().getItem(key); } catch { return null; } // storage can be blocked
}
function store(storage: () => Storage, key: string, value: string): void {
    try { storage().setItem(key, value); } catch { /* the choice then lasts for this page */ }
}

class Backdrop {
    private renderer: SpaceRenderer | null = null;
    private request = 0;
    private last = 0;
    private time = 0;
    private travel = 0;
    private warp: number;
    private pointer: [number, number] = [0, 0];
    private aim: [number, number] = [0, 0];
    private slowFrames = 0;
    private moving = false;

    constructor(private readonly canvas: HTMLCanvasElement) {
        // The jump opens the first page of a visit only.
        this.warp = canvas.hasAttribute("data-warp") && stored(() => sessionStorage, WARP_KEY) === null ? 1 : 0;
        store(() => sessionStorage, WARP_KEY, "1");
        this.open();
        canvas.addEventListener("webglcontextlost", (event) => { event.preventDefault(); this.renderer = null; });
        canvas.addEventListener("webglcontextrestored", () => { this.open(); this.schedule(); });
        addEventListener("pagehide", () => { this.renderer?.dispose(); this.renderer = null; });
        addEventListener("pageshow", (event) => { if (event.persisted) { this.open(); this.schedule(); } });
        addEventListener("pointermove", (event) => {
            this.aim = [(event.clientX / innerWidth) * 2 - 1, (event.clientY / innerHeight) * 2 - 1];
        }, { passive: true });
        // Without animation the bodies still have to follow the page.
        addEventListener("scroll", () => this.schedule(), { passive: true });
        addEventListener("resize", () => this.schedule());
        document.addEventListener("visibilitychange", () => this.schedule());
    }

    setMoving(moving: boolean): void {
        this.moving = moving;
        if (!moving) this.warp = 0;
        this.schedule();
    }

    private open(): void {
        try {
            this.renderer = SpaceRenderer.create(this.canvas, document.querySelectorAll<HTMLElement>("[data-body]"));
        } catch (error) {
            console.warn("The backdrop is not available:", error);
            this.renderer = null;
        }
    }

    private schedule(): void {
        if (this.request !== 0 || !this.renderer || document.hidden) return;
        this.last = 0;
        this.request = requestAnimationFrame((now) => this.tick(now));
    }

    private tick(now: number): void {
        this.request = 0;
        if (!this.renderer || document.hidden) return;
        const elapsed = this.last === 0 ? 16 : now - this.last;
        this.last = now;
        if (this.moving) this.advance(Math.min(elapsed, 100) / 1000, elapsed);
        const frame: Frame = { time: this.time, warp: this.warp ** 2, travel: this.travel, pointer: this.pointer, still: !this.moving };
        this.renderer.draw(frame);
        if (this.moving) this.request = requestAnimationFrame((next) => this.tick(next));
    }

    private advance(seconds: number, elapsedMs: number): void {
        this.time += seconds;
        this.warp = Math.max(0, this.warp - seconds / WARP_SECONDS);
        this.travel += seconds * (0.006 + 0.5 * this.warp ** 2);
        for (const i of [0, 1] as const) this.pointer[i] += (this.aim[i] - this.pointer[i]) * Math.min(1, seconds * 3);
        // A device that cannot keep up gets a coarser picture, down to half resolution.
        this.slowFrames = elapsedMs > SLOW_FRAME_MS ? this.slowFrames + 1 : Math.max(0, this.slowFrames - 1);
        if (this.slowFrames > 30 && this.renderer) {
            this.slowFrames = 0;
            this.renderer.resolution = Math.max(0.5, this.renderer.resolution * 0.7);
        }
    }
}

// Blocks below the fold materialize when they scroll into view.
function revealOnScroll(): void {
    const waiting = [...document.querySelectorAll<HTMLElement>("[data-reveal]")].filter((e) => e.getBoundingClientRect().top > innerHeight);
    const observer = new IntersectionObserver((entries) => {
        for (const { target, isIntersecting } of entries) {
            if (!isIntersecting) continue;
            observer.unobserve(target);
            target.classList.replace("waiting", "arriving");
            target.addEventListener("animationend", () => target.classList.remove("arriving"), { once: true });
        }
    }, { rootMargin: "0px 0px -8% 0px" });
    for (const element of waiting) {
        element.classList.add("waiting");
        observer.observe(element);
    }
}

export function startSpace(): void {
    const canvas = document.querySelector<HTMLCanvasElement>("#space");
    const backdrop = canvas ? new Backdrop(canvas) : null;
    const button = document.querySelector<HTMLButtonElement>("#motion-toggle");
    const reduced = matchMedia("(prefers-reduced-motion: reduce)");
    const apply = (): void => {
        const choice = stored(() => localStorage, MOTION_KEY);
        const moving = choice === null ? !reduced.matches : choice === "on";
        setMoving(moving);
    };
    const setMoving = (moving: boolean): void => {
        document.documentElement.dataset["motion"] = moving ? "on" : "off";
        backdrop?.setMoving(moving);
        // An animated image cannot be paused: it changes places with its still version.
        for (const image of document.querySelectorAll<HTMLImageElement>("img[data-still]")) {
            image.dataset["animated"] ??= image.src;
            const source = moving ? image.dataset["animated"] : image.dataset["still"]!;
            if (image.src !== new URL(source, location.href).href) image.src = source;
        }
        if (button) {
            button.hidden = false;
            button.textContent = moving ? "Stop animations" : "Play animations";
        }
    };
    button?.addEventListener("click", () => {
        const moving = document.documentElement.dataset["motion"] !== "on";
        store(() => localStorage, MOTION_KEY, moving ? "on" : "off");
        setMoving(moving);
    });
    reduced.addEventListener("change", apply);
    apply();
    if (document.documentElement.dataset["motion"] === "on") revealOnScroll();

    const status = document.querySelector<HTMLElement>("#webgpu-status");
    if (status) {
        const found = "gpu" in navigator;
        status.textContent = found ? "WebGPU found in this browser." : "This browser has no WebGPU, which the editor needs.";
        status.dataset["found"] = String(found);
    }
}

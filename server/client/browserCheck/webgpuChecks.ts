// WebGPU checks (types from the DOM library). They mirror engine/gpu/GpuContext.cpp: the engine asks for a high-performance adapter
// (except on Windows, where Chrome ignores the option and warns about it), then for a device with the
// default limits and no optional features, so every WebGPU device is enough; nothing beyond the core API
// is required. The renderer runs compute passes over storage buffers (engine/shaders), so the probe also
// builds a small compute pipeline. The probe runs once, shared by the three checks, and destroys its device.

import type { Check, CheckResult, Fact } from "./types.js";

// Adapter limits worth knowing for a GPU-driven renderer (the engine itself only needs the defaults).
const REPORTED_LIMITS = [
    "maxBufferSize",
    "maxStorageBufferBindingSize",
    "maxStorageBuffersPerShaderStage",
    "maxComputeWorkgroupStorageSize",
    "maxComputeInvocationsPerWorkgroup",
    "maxTextureDimension2D",
    "maxBindGroups",
] as const;

const PROBE_SHADER = /* wgsl */ `
@group(0) @binding(0) var<storage, read_write> data: array<u32>;

@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) id: vec3u) {
    if (id.x < arrayLength(&data)) {
        data[id.x] = id.x * 2u;
    }
}`;

const TIMEOUT_MS = 10_000;

interface ProbeResult {
    api: boolean;
    adapter: { facts: Fact[]; fallback: boolean } | null;
    adapterError: string;
    device: { facts: Fact[] } | null;
    deviceError: string;
    pipelineError: string;
}

function withTimeout<T>(promise: Promise<T>, what: string): Promise<T> {
    let timer: ReturnType<typeof setTimeout> | undefined;
    const timeout = new Promise<never>((_, reject) => {
        timer = setTimeout(() => reject(new Error(`${what} did not answer within ${TIMEOUT_MS / 1000} s`)), TIMEOUT_MS);
    });
    return Promise.race([promise, timeout]).finally(() => clearTimeout(timer));
}

function message(error: unknown): string {
    return error instanceof Error ? error.message : String(error);
}

function isWindows(): boolean {
    const data = (navigator as Navigator & { userAgentData?: { platform?: string } }).userAgentData;
    return /Win/.test(data?.platform || navigator.userAgent);
}

function isLinuxDesktop(): boolean {
    return /Linux/.test(navigator.userAgent) && !/Android/.test(navigator.userAgent);
}

export function webGpuHelp(): string {
    let help = "Use a browser with WebGPU: Chrome or Edge 113 or newer is recommended (Firefox 141+ on Windows, Safari 26+).";
    if (isLinuxDesktop()) {
        help += " On Linux WebGPU may be off by default: in Chrome open chrome://flags, enable #enable-unsafe-webgpu and #enable-vulkan, then restart the browser.";
    }
    help += " Also make sure hardware acceleration is on in the browser settings and the graphics driver is up to date.";
    return help;
}

class WebGpuProbe {
    private result: Promise<ProbeResult> | null = null;

    run(): Promise<ProbeResult> {
        this.result ??= this.probe();
        return this.result;
    }

    private async probe(): Promise<ProbeResult> {
        const result: ProbeResult = { api: false, adapter: null, adapterError: "", device: null, deviceError: "", pipelineError: "" };
        const gpu = (navigator as Navigator & { gpu?: GPU }).gpu; // undefined where WebGPU is missing
        if (!gpu) return result;
        result.api = true;

        let adapter: GPUAdapter | null = null;
        try {
            adapter = await withTimeout(gpu.requestAdapter(isWindows() ? {} : { powerPreference: "high-performance" }), "requestAdapter()");
        } catch (error) {
            result.adapterError = message(error);
        }
        if (!adapter) {
            result.adapterError ||= "requestAdapter() returned no adapter.";
            return result;
        }
        // adapter.info is missing in older browsers, which had adapter.isFallbackAdapter instead.
        const legacy = adapter as GPUAdapter & { info?: Partial<GPUAdapterInfo>; isFallbackAdapter?: boolean };
        const info: Partial<GPUAdapterInfo> = legacy.info ?? {};
        const fallback = Boolean(info.isFallbackAdapter ?? legacy.isFallbackAdapter);
        const facts: Fact[] = [];
        if (info.vendor) facts.push({ label: "Vendor", value: info.vendor });
        if (info.architecture) facts.push({ label: "Architecture", value: info.architecture });
        if (info.device) facts.push({ label: "Device", value: info.device });
        if (info.description) facts.push({ label: "Description", value: info.description });
        facts.push({ label: "Software (fallback) adapter", value: fallback ? "yes" : "no" });
        if (typeof gpu.getPreferredCanvasFormat === "function") facts.push({ label: "Preferred canvas format", value: gpu.getPreferredCanvasFormat() });
        const features = [...adapter.features].sort();
        facts.push({ label: "Adapter features", value: features.length ? features.join(", ") : "none" });
        result.adapter = { facts, fallback };

        const limits = adapter.limits as unknown as Record<string, unknown>;
        const limitFacts: Fact[] = [];
        for (const name of REPORTED_LIMITS) {
            const value = limits[name];
            if (typeof value === "number") limitFacts.push({ label: name, value: value.toLocaleString("en-US") });
        }

        let device: GPUDevice | null = null;
        try {
            const pending = adapter.requestDevice({ label: "Verteron browser check" });
            try {
                device = await withTimeout(pending, "requestDevice()");
            } catch (error) {
                pending.then((late) => late.destroy(), () => {}); // a device that arrives after the timeout is not kept either
                throw error;
            }
            result.device = { facts: limitFacts };
            const module = device.createShaderModule({ label: "browser check", code: PROBE_SHADER });
            const errors = (await module.getCompilationInfo()).messages.filter((m) => m.type === "error");
            if (errors.length) {
                result.pipelineError = errors.map((m) => `line ${m.lineNum}: ${m.message}`).join("; ");
            } else {
                await withTimeout(device.createComputePipelineAsync({ label: "browser check", layout: "auto", compute: { module, entryPoint: "main" } }), "createComputePipelineAsync()");
            }
        } catch (error) {
            if (result.device) result.pipelineError = message(error);
            else result.deviceError = message(error);
        } finally {
            device?.destroy(); // the probe device is not kept (no GPU memory left behind)
        }
        return result;
    }
}

export function webGpuChecks(): Check[] {
    const probe = new WebGpuProbe();
    return [
        {
            id: "webgpu-api",
            group: "graphics",
            title: "WebGPU API",
            requirement: "required",
            enables: "the renderer of the engine and the editor viewport",
            async run(): Promise<CheckResult> {
                const r = await probe.run();
                if (!r.api) {
                    const insecure = !window.isSecureContext ? " The page is not served over HTTPS, and browsers offer WebGPU only on secure pages." : "";
                    return { status: "missing", summary: `navigator.gpu is not available.${insecure}`, help: webGpuHelp() };
                }
                return { status: "ok", summary: "navigator.gpu is available." };
            },
        },
        {
            id: "webgpu-adapter",
            group: "graphics",
            title: "GPU adapter",
            requirement: "required",
            enables: "access to the graphics card",
            async run(): Promise<CheckResult> {
                const r = await probe.run();
                if (!r.api) return { status: "missing", summary: "Skipped: WebGPU is not available.", help: webGpuHelp() };
                if (!r.adapter) {
                    return {
                        status: "missing",
                        summary: `No GPU adapter: ${r.adapterError}`,
                        help: "The browser has WebGPU but offers no adapter: the GPU or its driver may be blocklisted. Update the graphics driver, turn on hardware acceleration, or try Chrome/Edge. " + webGpuHelp(),
                    };
                }
                if (r.adapter.fallback) {
                    return {
                        status: "warn",
                        summary: "Only a software (fallback) adapter is available: the editor works, but slowly.",
                        facts: r.adapter.facts,
                        help: "Turn on hardware acceleration in the browser settings and update the graphics driver.",
                    };
                }
                return { status: "ok", summary: "A hardware GPU adapter is available.", facts: r.adapter.facts };
            },
        },
        {
            id: "webgpu-device",
            group: "graphics",
            title: "GPU device and compute shaders",
            requirement: "required",
            enables: "rendering, GPU culling and the compute passes of the renderer",
            async run(): Promise<CheckResult> {
                const r = await probe.run();
                if (!r.adapter) return { status: "missing", summary: "Skipped: no GPU adapter.", help: webGpuHelp() };
                if (!r.device) {
                    return { status: "missing", summary: `requestDevice() failed: ${r.deviceError}`, help: "Restart the browser; if it persists, update the graphics driver. " + webGpuHelp() };
                }
                if (r.pipelineError) {
                    return {
                        status: "missing",
                        summary: `A compute pipeline could not be created: ${r.pipelineError}`,
                        facts: r.device.facts,
                        help: "Update the browser and the graphics driver.",
                    };
                }
                return {
                    status: "ok",
                    summary: "A device was created and a WGSL compute pipeline compiled (the engine uses the default limits; the adapter's limits are shown).",
                    facts: r.device.facts,
                };
            },
        },
    ];
}

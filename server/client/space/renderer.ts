// Draws the star field and the page's bodies into one fixed canvas behind the content. WebGL2 and not
// WebGPU, so that visitors whose browser cannot run the editor still see the site as it is meant to be.

import { bodyShape, type BodyShape } from "./bodies.js";
import { FLOATS_PER_VERTEX } from "./geometry.js";
import { BODY_FRAGMENT, BODY_VERTEX, STAR_FRAGMENT, STAR_VERTEX } from "./shaders.js";

const STARS = 420;
const REVEAL_SECONDS = 1.8;

interface GpuPart { vao: WebGLVertexArrayObject; buffer: WebGLBuffer; vertices: number }
interface Body { element: HTMLElement; shape: BodyShape; parts: GpuPart[]; seenAt: number | null }

export interface Frame {
    time: number;    // seconds of animation
    warp: number;    // 1 at the start of the opening jump, 0 afterwards
    travel: number;  // how far the camera flew through the stars
    pointer: readonly [number, number]; // -1..1
    still: boolean;  // no animation: bodies are fully formed
}

export class SpaceRenderer {
    private readonly stars: GpuPart;
    private readonly starProgram: WebGLProgram;
    private readonly bodyProgram: WebGLProgram;
    private readonly bodies: Body[] = [];
    private readonly uniforms: Record<"view" | "scroll" | "rotation" | "aspect" | "cut" | "wire" | "line", WebGLUniformLocation | null>;
    resolution = Math.min(window.devicePixelRatio || 1, 1.5);

    static create(canvas: HTMLCanvasElement, stages: Iterable<HTMLElement>): SpaceRenderer | null {
        const gl = canvas.getContext("webgl2", { antialias: true, alpha: true, powerPreference: "low-power" });
        if (!gl || gl.isContextLost()) return null;
        return new SpaceRenderer(gl, canvas, stages);
    }

    private constructor(private readonly gl: WebGL2RenderingContext, private readonly canvas: HTMLCanvasElement, stages: Iterable<HTMLElement>) {
        this.starProgram = this.program(STAR_VERTEX, STAR_FRAGMENT);
        this.bodyProgram = this.program(BODY_VERTEX, BODY_FRAGMENT);
        const at = (program: WebGLProgram, name: string) => gl.getUniformLocation(program, name);
        this.uniforms = {
            view: at(this.starProgram, "uView"), scroll: at(this.starProgram, "uScroll"),
            rotation: at(this.bodyProgram, "uRotation"), aspect: at(this.bodyProgram, "uAspect"),
            cut: at(this.bodyProgram, "uCut"), wire: at(this.bodyProgram, "uWire"), line: at(this.bodyProgram, "uLine"),
        };
        this.stars = this.upload(starField(), [4]);
        for (const element of stages) {
            const shape = bodyShape(element.dataset["body"] ?? "");
            if (shape) this.bodies.push({ element, shape, parts: shape.parts.map((p) => this.upload(p.mesh, [3, 3, 3])), seenAt: null });
        }
        gl.clearColor(0, 0, 0, 0);
    }

    draw(frame: Frame): void {
        const { gl, canvas, uniforms } = this;
        const width = canvas.clientWidth, height = canvas.clientHeight;
        const w = Math.max(1, Math.round(width * this.resolution)), h = Math.max(1, Math.round(height * this.resolution));
        if (canvas.width !== w || canvas.height !== h) {
            canvas.width = w;
            canvas.height = h;
        }
        gl.viewport(0, 0, w, h);
        gl.depthMask(true);
        gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
        gl.enable(gl.BLEND);
        gl.blendFunc(gl.ONE, gl.ONE);

        gl.disable(gl.DEPTH_TEST);
        gl.useProgram(this.starProgram);
        gl.uniform3f(uniforms.view, width / height, frame.travel, Math.max(0.35 * frame.warp, 0.0016));
        gl.uniform1f(uniforms.scroll, window.scrollY / Math.max(height, 1) % 8 * 0.5);
        gl.bindVertexArray(this.stars.vao);
        gl.drawArrays(gl.LINES, 0, this.stars.vertices);

        gl.enable(gl.DEPTH_TEST);
        gl.useProgram(this.bodyProgram);
        gl.uniform1f(uniforms.line, Math.max(0.6, 0.75 * this.resolution));
        for (const body of this.bodies) {
            const rect = body.element.getBoundingClientRect();
            if (rect.width === 0 || rect.bottom < 0 || rect.top > height || rect.right < 0 || rect.left > width) continue;
            body.seenAt ??= frame.time;
            const formed = frame.still ? 1 : Math.min(1, (frame.time - body.seenAt) / REVEAL_SECONDS);
            const eased = 1 - (1 - formed) ** 3;
            gl.viewport(rect.left * this.resolution, h - rect.bottom * this.resolution, rect.width * this.resolution, rect.height * this.resolution);
            gl.uniform1f(uniforms.aspect, rect.width / rect.height);
            gl.uniform1f(uniforms.cut, -1.7 * (1 - eased) + 0.1 * Math.sin(frame.time * 0.45));
            const world = multiply(rotateX(body.shape.tilt + frame.pointer[1] * 0.18), rotateY(0.6 + frame.time * body.shape.spin + frame.pointer[0] * 0.3));
            for (const wire of [0, 1]) {
                gl.uniform1f(uniforms.wire, wire);
                gl.depthMask(wire === 0);
                if (wire === 0) gl.disable(gl.BLEND); else gl.enable(gl.BLEND);
                body.parts.forEach((part, i) => {
                    const { tilt, spin } = body.shape.parts[i]!;
                    const own = multiply(multiply(rotateX(tilt[0]), rotateZ(tilt[2])), rotateY(tilt[1] + frame.time * spin));
                    gl.uniformMatrix3fv(uniforms.rotation, false, multiply(world, own));
                    gl.bindVertexArray(part.vao);
                    gl.drawArrays(gl.TRIANGLES, 0, part.vertices);
                });
            }
        }
        gl.bindVertexArray(null);
    }

    dispose(): void {
        const { gl } = this;
        for (const part of [this.stars, ...this.bodies.flatMap((b) => b.parts)]) {
            gl.deleteVertexArray(part.vao);
            gl.deleteBuffer(part.buffer);
        }
        this.bodies.length = 0;
        gl.deleteProgram(this.starProgram);
        gl.deleteProgram(this.bodyProgram);
    }

    private upload(data: Float32Array<ArrayBuffer>, sizes: number[]): GpuPart {
        const { gl } = this;
        const vao = gl.createVertexArray(), buffer = gl.createBuffer();
        gl.bindVertexArray(vao);
        gl.bindBuffer(gl.ARRAY_BUFFER, buffer);
        gl.bufferData(gl.ARRAY_BUFFER, data, gl.STATIC_DRAW);
        const floats = sizes.length === 1 ? sizes[0]! : FLOATS_PER_VERTEX;
        let offset = 0;
        sizes.forEach((size, i) => {
            gl.enableVertexAttribArray(i);
            gl.vertexAttribPointer(i, size, gl.FLOAT, false, floats * 4, offset * 4);
            offset += size;
        });
        gl.bindVertexArray(null);
        return { vao, buffer, vertices: data.length / floats };
    }

    private program(vertex: string, fragment: string): WebGLProgram {
        const { gl } = this;
        const program = gl.createProgram();
        for (const [type, source] of [[gl.VERTEX_SHADER, vertex], [gl.FRAGMENT_SHADER, fragment]] as const) {
            const shader = gl.createShader(type);
            if (!shader) throw new Error("no shader");
            gl.shaderSource(shader, source);
            gl.compileShader(shader);
            gl.attachShader(program, shader);
            gl.deleteShader(shader); // freed with the program
        }
        gl.linkProgram(program);
        if (!gl.getProgramParameter(program, gl.LINK_STATUS) && !gl.isContextLost()) {
            throw new Error(`backdrop shader: ${gl.getProgramInfoLog(program) ?? ""} ${(gl.getAttachedShaders(program) ?? []).map((s) => gl.getShaderInfoLog(s)).join(" ")}`);
        }
        return program;
    }
}

// Two vertices per star (head and tail); a fixed seed gives every visit the same sky.
function starField(): Float32Array<ArrayBuffer> {
    const data = new Float32Array(STARS * 8);
    let seed = 1701;
    const random = () => (seed = (seed * 16807) % 2147483647) / 2147483647;
    for (let i = 0; i < STARS; i++) {
        const x = (random() * 2 - 1) * 2.2, y = (random() * 2 - 1) * 1.6, z = random();
        data.set([x, y, z, 0, x, y, z, 1], i * 8);
    }
    return data;
}

// Column-major 3x3 matrices.
type Mat3 = number[];
const rotateX = (a: number): Mat3 => [1, 0, 0, 0, Math.cos(a), Math.sin(a), 0, -Math.sin(a), Math.cos(a)];
const rotateY = (a: number): Mat3 => [Math.cos(a), 0, -Math.sin(a), 0, 1, 0, Math.sin(a), 0, Math.cos(a)];
const rotateZ = (a: number): Mat3 => [Math.cos(a), Math.sin(a), 0, -Math.sin(a), Math.cos(a), 0, 0, 0, 1];
function multiply(a: Mat3, b: Mat3): Mat3 {
    return Array.from({ length: 9 }, (_, i) => {
        const row = i % 3, column = i - row;
        return a[row]! * b[column]! + a[row + 3]! * b[column + 1]! + a[row + 6]! * b[column + 2]!;
    });
}

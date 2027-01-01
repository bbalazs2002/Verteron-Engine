// The bodies a page can show: <div class="stage" data-body="core">. A body is made of parts that turn on
// their own axes. Every body fits in a sphere of radius 1.5.

import { MeshBuilder, type Vec3 } from "./geometry.js";

export interface Part {
    mesh: Float32Array<ArrayBuffer>;
    tilt: Vec3;     // Euler angles, radians
    spin: number;   // radians per second around the part's own Y axis
}

export interface BodyShape {
    parts: Part[];
    spin: number;   // the whole body, around the vertical axis
    tilt: number;   // towards the viewer
}

function mesh(make: (m: MeshBuilder) => void): Float32Array<ArrayBuffer> {
    const builder = new MeshBuilder();
    make(builder);
    return builder.build();
}

const circle = (radius: number) => (t: number): Vec3 => [Math.cos(t * Math.PI * 2) * radius, 0, Math.sin(t * Math.PI * 2) * radius];

const SHAPES: Record<string, () => BodyShape> = {
    // A geodesic reactor inside three gimbal rings.
    core: () => ({
        spin: 0.1, tilt: 0.3,
        parts: [
            { mesh: mesh((m) => m.geodesic(2, 0.72)), tilt: [0.2, 0, 0], spin: 0.18 },
            { mesh: mesh((m) => m.tube(circle(1.0), 48, 4, 0.05)), tilt: [1.15, 0, 0.25], spin: -0.3 },
            { mesh: mesh((m) => m.tube(circle(1.2), 56, 4, 0.045)), tilt: [0.35, 0, -0.7], spin: 0.24 },
            { mesh: mesh((m) => m.tube(circle(1.42), 64, 4, 0.06)), tilt: [-0.25, 0, 0.3], spin: -0.14 },
        ],
    }),
    // A closed curve swept into a surface.
    knot: () => ({
        spin: 0.22, tilt: 0.45,
        parts: [{
            mesh: mesh((m) => m.tube((t) => {
                const a = t * Math.PI * 2, r = 0.9 + 0.36 * Math.cos(3 * a);
                return [r * Math.cos(2 * a), 0.5 * Math.sin(3 * a), r * Math.sin(2 * a)];
            }, 120, 6, 0.19)),
            tilt: [1.2, 0, 0], spin: 0,
        }],
    }),
    // Blocks in and out of place.
    blocks: () => ({
        spin: 0.2, tilt: 0.5,
        parts: [
            { mesh: mesh((m) => { m.box([-0.42, -0.5, 0.3], [0.8, 0.8, 0.8]); m.box([0.5, -0.5, -0.3], [0.8, 0.8, 0.8]); m.box([0.0, 0.36, 0.0], [0.72, 0.72, 0.72]); }), tilt: [0, 0, 0], spin: 0 },
            { mesh: mesh((m) => m.tube(circle(1.38), 40, 4, 0.035)), tilt: [0.5, 0, 0.35], spin: 0.3 },
        ],
    }),
    // A cut crystal and the collar that holds it.
    crystal: () => ({
        spin: 0.3, tilt: 0.3,
        parts: [
            { mesh: mesh((m) => m.lathe([[0, 1.4], [0.46, 0.72], [0.56, -0.35], [0, -1.4]], 6)), tilt: [0, 0, 0.18], spin: 0.12 },
            { mesh: mesh((m) => m.tube(circle(0.95), 24, 4, 0.07)), tilt: [0.12, 0, 0.18], spin: -0.4 },
        ],
    }),
    // A delta-winged courier with two drive pods.
    courier: () => ({
        spin: 0.24, tilt: 0.42,
        parts: [{
            mesh: mesh((m) => {
                const nose: Vec3 = [0, 0, 1.4], top: Vec3 = [0, 0.3, -0.45], keel: Vec3 = [0, -0.2, -0.45], tail: Vec3 = [0, 0.04, -0.85], middle: Vec3 = [0, 0.03, -0.2];
                for (const s of [-1, 1]) {
                    const shoulder: Vec3 = [0.34 * s, 0.03, 0.1], tip: Vec3 = [1.15 * s, -0.1, -0.95], root: Vec3 = [0.34 * s, 0.03, -0.72];
                    m.face([nose, shoulder, top], middle);
                    m.face([nose, shoulder, keel], middle);
                    m.face([shoulder, root, top], middle);
                    m.face([shoulder, root, keel], middle);
                    m.face([root, tail, top], middle);
                    m.face([root, tail, keel], middle);
                    m.face([shoulder, tip, root], [0.5 * s, -0.5, -0.5]);
                    m.box([0.78 * s, 0.1, -0.62], [0.13, 0.13, 0.95]);
                }
            }),
            tilt: [0, 0, 0], spin: 0,
        }],
    }),
};

export function bodyShape(name: string): BodyShape | null {
    return SHAPES[name]?.() ?? null;
}

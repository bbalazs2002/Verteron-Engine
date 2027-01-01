// The website's 3D bodies as flat-shaded triangle lists. Each vertex carries a barycentric coordinate for
// the wireframe; the inner diagonals of a polygon are marked so that they are not drawn.

export type Vec3 = readonly [number, number, number];

export const FLOATS_PER_VERTEX = 9; // position, normal, barycentric

export class MeshBuilder {
    private readonly data: number[] = [];

    // A convex polygon. `inside` is any point behind the face: the normal points away from it.
    face(points: readonly Vec3[], inside: Vec3): void {
        const a = points[0]!, b = points[1]!, c = points[2]!;
        let n = normalize(cross(sub(b, a), sub(c, a)));
        if (dot(n, sub(a, inside)) < 0) n = [-n[0], -n[1], -n[2]];
        const last = points.length - 2;
        for (let i = 1; i <= last; i++) {
            // The edge opposite a corner is where that corner's coordinate is 0; +1 hides it.
            const hideC = i === 1 ? 0 : 1;    // edge a-b
            const hideB = i === last ? 0 : 1; // edge a-c
            this.vertex(points[0]!, n, 1, hideB, hideC);
            this.vertex(points[i]!, n, 0, 1 + hideB, hideC);
            this.vertex(points[i + 1]!, n, 0, hideB, 1 + hideC);
        }
    }

    box(center: Vec3, size: Vec3): void {
        const corner = (x: number, y: number, z: number): Vec3 =>
            [center[0] + (x * size[0]) / 2, center[1] + (y * size[1]) / 2, center[2] + (z * size[2]) / 2];
        for (const s of [-1, 1]) {
            this.face([corner(s, -1, -1), corner(s, 1, -1), corner(s, 1, 1), corner(s, -1, 1)], center);
            this.face([corner(-1, s, -1), corner(1, s, -1), corner(1, s, 1), corner(-1, s, 1)], center);
            this.face([corner(-1, -1, s), corner(1, -1, s), corner(1, 1, s), corner(-1, 1, s)], center);
        }
    }

    // A tube around a closed curve; `sides` corners per cross-section.
    tube(curve: (t: number) => Vec3, segments: number, sides: number, radius: number): void {
        const rings: Vec3[][] = [];
        const centers: Vec3[] = [];
        for (let i = 0; i < segments; i++) {
            const t = i / segments;
            const p = curve(t);
            const ahead = curve((t + 1e-3) % 1), behind = curve((t - 1e-3 + 1) % 1);
            const tangent = normalize(sub(ahead, behind));
            const bend: Vec3 = [ahead[0] + behind[0], ahead[1] + behind[1], ahead[2] + behind[2]];
            const binormal = normalize(cross(tangent, bend));
            const normal = cross(binormal, tangent);
            centers.push(p);
            rings.push(Array.from({ length: sides }, (_, k) => {
                const angle = ((k + 0.5) / sides) * Math.PI * 2;
                const c = Math.cos(angle) * radius, s = Math.sin(angle) * radius;
                return [p[0] + normal[0] * c + binormal[0] * s, p[1] + normal[1] * c + binormal[1] * s, p[2] + normal[2] * c + binormal[2] * s] as Vec3;
            }));
        }
        for (let i = 0; i < segments; i++) {
            const a = rings[i]!, b = rings[(i + 1) % segments]!;
            for (let k = 0; k < sides; k++) this.face([a[k]!, b[k]!, b[(k + 1) % sides]!, a[(k + 1) % sides]!], centers[i]!);
        }
    }

    // A shape of revolution around Y from a profile of (radius, height) pairs; radius 0 closes an end.
    lathe(profile: ReadonlyArray<readonly [number, number]>, sides: number): void {
        const at = (r: number, y: number, k: number): Vec3 =>
            [Math.cos((k / sides) * Math.PI * 2) * r, y, Math.sin((k / sides) * Math.PI * 2) * r];
        for (let i = 0; i + 1 < profile.length; i++) {
            const [r0, y0] = profile[i]!, [r1, y1] = profile[i + 1]!;
            const inside: Vec3 = [0, (y0 + y1) / 2, 0];
            for (let k = 0; k < sides; k++) {
                if (r0 === 0) this.face([at(0, y0, 0), at(r1, y1, k), at(r1, y1, k + 1)], inside);
                else if (r1 === 0) this.face([at(0, y1, 0), at(r0, y0, k), at(r0, y0, k + 1)], inside);
                else this.face([at(r0, y0, k), at(r0, y0, k + 1), at(r1, y1, k + 1), at(r1, y1, k)], inside);
            }
        }
    }

    geodesic(subdivisions: number, radius: number): void {
        const g = (1 + Math.sqrt(5)) / 2;
        const v: Vec3[] = [[-1, g, 0], [1, g, 0], [-1, -g, 0], [1, -g, 0], [0, -1, g], [0, 1, g], [0, -1, -g], [0, 1, -g], [g, 0, -1], [g, 0, 1], [-g, 0, -1], [-g, 0, 1]];
        const index = "0,11,5,0,5,1,0,1,7,0,7,10,0,10,11,1,5,9,5,11,4,11,10,2,10,7,6,7,1,8,3,9,4,3,4,2,3,2,6,3,6,8,3,8,9,4,9,5,2,4,11,6,2,10,8,6,7,9,8,1".split(",").map(Number);
        const split = (a: Vec3, b: Vec3, c: Vec3, depth: number): void => {
            if (depth === 0) {
                this.face([a, b, c].map((p) => scale(normalize(p), radius)), [0, 0, 0]);
                return;
            }
            const ab = middle(a, b), bc = middle(b, c), ca = middle(c, a);
            split(a, ab, ca, depth - 1);
            split(ab, b, bc, depth - 1);
            split(ca, bc, c, depth - 1);
            split(ab, bc, ca, depth - 1);
        };
        for (let i = 0; i < index.length; i += 3) split(normalize(v[index[i]!]!), normalize(v[index[i + 1]!]!), normalize(v[index[i + 2]!]!), subdivisions);
    }

    build(): Float32Array<ArrayBuffer> {
        return new Float32Array(this.data);
    }

    private vertex(p: Vec3, n: Vec3, x: number, y: number, z: number): void {
        this.data.push(p[0], p[1], p[2], n[0], n[1], n[2], x, y, z);
    }
}

const sub = (a: Vec3, b: Vec3): Vec3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const dot = (a: Vec3, b: Vec3): number => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const scale = (a: Vec3, s: number): Vec3 => [a[0] * s, a[1] * s, a[2] * s];
const middle = (a: Vec3, b: Vec3): Vec3 => normalize([a[0] + b[0], a[1] + b[1], a[2] + b[2]]);
const cross = (a: Vec3, b: Vec3): Vec3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
function normalize(a: Vec3): Vec3 {
    const length = Math.hypot(a[0], a[1], a[2]) || 1;
    return [a[0] / length, a[1] / length, a[2] / length];
}

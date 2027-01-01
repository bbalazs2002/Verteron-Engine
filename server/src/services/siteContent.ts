// The website's generated content: the rendered user guide and the SDK release it links to
// (scripts/site-content.mjs writes generated/site.json during `npm run build`).

import { readFile } from "node:fs/promises";
import path from "node:path";

export interface GuidePage {
    slug: string;
    title: string;
    summary: string; // plain text
    html: string;
}

export interface SdkRelease {
    version: string;
    experimental: boolean;
    page: string; // the GitHub release
    zip: string;
    tarGz: string;
}

export interface SiteContent {
    repository: string;
    sdk: SdkRelease;
    guide: GuidePage[];
}

// The releases the project owner declared stable. Every other one is experimental, 1.0.0 and later included:
// a version is added here only when the owner asks for that release to be stable, before it is built.
export const STABLE_RELEASES: { app: readonly string[]; sdk: readonly string[] } = { app: [], sdk: [] };

export function isExperimental(version: string, stable: readonly string[]): boolean {
    return !stable.includes(version);
}

export function sdkRelease(repository: string, version: string): SdkRelease {
    const files = `${repository}/releases/download/sdk-v${version}/verteron-sdk-${version}`;
    return {
        version,
        experimental: isExperimental(version, STABLE_RELEASES.sdk),
        page: `${repository}/releases/tag/sdk-v${version}`,
        zip: `${files}.zip`,
        tarGz: `${files}.tar.gz`,
    };
}

export async function loadSiteContent(rootDir: string): Promise<SiteContent> {
    const raw = JSON.parse(await readFile(path.join(rootDir, "generated", "site.json"), "utf8")) as {
        repository: string;
        sdkVersion: string;
        guide: GuidePage[];
    };
    return { repository: raw.repository, sdk: sdkRelease(raw.repository, raw.sdkVersion), guide: raw.guide };
}

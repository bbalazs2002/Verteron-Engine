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

// Every SDK before 1.0.0 is experimental, and so are later pre-releases (1.1.0-rc.1).
export function isExperimental(version: string): boolean {
    return version.startsWith("0.") || version.includes("-");
}

export function sdkRelease(repository: string, version: string): SdkRelease {
    const files = `${repository}/releases/download/sdk-v${version}/verteron-sdk-${version}`;
    return {
        version,
        experimental: isExperimental(version),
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

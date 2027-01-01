// The website's generated content: the rendered user guide and the SDK releases it links to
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
    sdk: SdkRelease; // the newest
    sdkDownloads: SdkRelease[]; // what the download page offers
    stableTags: string[];
    guide: GuidePage[];
}

// Every release is experimental unless its tag is in deploy/stable-releases.txt (the release workflows read
// the same list).
export function isExperimental(tag: string, stableTags: readonly string[]): boolean {
    return !stableTags.includes(tag);
}

export function sdkRelease(repository: string, version: string, stableTags: readonly string[]): SdkRelease {
    const files = `${repository}/releases/download/sdk-v${version}/verteron-sdk-${version}`;
    return {
        version,
        experimental: isExperimental(`sdk-v${version}`, stableTags),
        page: `${repository}/releases/tag/sdk-v${version}`,
        zip: `${files}.zip`,
        tarGz: `${files}.tar.gz`,
    };
}

// The latest stable release and the two before it; while none is stable, the three newest. `releases` is newest
// first. Newer experimental ones than the stable one are left to the GitHub releases page.
export function sdkDownloads(releases: readonly SdkRelease[]): SdkRelease[] {
    const stable = releases.findIndex((r) => !r.experimental);
    const first = Math.max(stable, 0);
    return releases.slice(first, first + 3);
}

export async function loadSiteContent(rootDir: string): Promise<SiteContent> {
    const raw = JSON.parse(await readFile(path.join(rootDir, "generated", "site.json"), "utf8")) as {
        repository: string;
        sdkVersions: string[];
        stableTags: string[];
        guide: GuidePage[];
    };
    const { repository, stableTags, guide } = raw;
    const releases = raw.sdkVersions.map((version) => sdkRelease(repository, version, stableTags));
    return { repository, stableTags, guide, sdk: releases[0]!, sdkDownloads: sdkDownloads(releases) };
}

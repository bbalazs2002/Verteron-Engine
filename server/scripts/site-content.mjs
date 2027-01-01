// Renders the user guide (docs/guide/*.md, which also reads well on GitHub) and the lists of releases into one
// JSON file for the website, so that the service needs no Markdown library at run time. Links are made
// relative to /docs/<slug>, so they work under any BASE_PATH. The Markdown is the project's own and trusted.

import { existsSync } from "node:fs";
import { mkdir, readdir, readFile, writeFile } from "node:fs/promises";
import path from "node:path";

import { Marked } from "marked";

const REPOSITORY = "https://github.com/bbalazs2002/Verteron-Engine";

// The pages in reading order.
const PAGES = ["getting-started", "editor", "building-a-game", "game-code", "export-and-hosting", "sdk", "self-hosting"];

// GitHub's heading anchors, so that `page.md#section` works in both places.
const anchor = (text) => text.toLowerCase().replace(/[^\p{L}\p{N}\s_-]/gu, "").trim().replace(/\s/g, "-");
const plain = (tokens) => tokens.map((t) => (t.tokens ? plain(t.tokens) : (t.text ?? ""))).join("");
const firstSentence = (text) => /^.*?[.!?](?=\s|$)/.exec(text)?.[0] ?? text;

function resolveLink(repo, slug, href) {
    if (/^(https?:|#)/.test(href)) return href;
    const [file, hash] = href.split("#");
    const target = path.join(repo, "docs", "guide", file);
    const inRepo = path.relative(repo, target).split(path.sep).join("/");
    const suffix = hash ? `#${hash}` : "";
    // Other repository files are links to GitHub; the image build has no copy of them, so test/sitePages.test.ts
    // checks those.
    const onSite = inRepo.startsWith("docs/guide/") || inRepo.startsWith("server/public/");
    if (onSite && !existsSync(target)) throw new Error(`docs/guide/${slug}.md links to a missing file: ${href}`);
    const page = /^docs\/guide\/([^/]+)\.md$/.exec(inRepo);
    if (page) return `${page[1]}${suffix}`;
    if (inRepo.startsWith("server/public/")) return `../static/${inRepo.slice("server/public/".length)}`;
    return `${REPOSITORY}/blob/main/${inRepo}${suffix}`;
}

export async function buildSiteContent(repo, outFile) {
    const files = (await readdir(path.join(repo, "docs", "guide"))).filter((f) => f.endsWith(".md")).map((f) => f.slice(0, -3));
    const unlisted = files.filter((f) => !PAGES.includes(f));
    if (unlisted.length > 0) throw new Error(`docs/guide pages missing from PAGES in site-content.mjs: ${unlisted.join(", ")}`);

    const guide = [];
    for (const slug of PAGES) {
        const marked = new Marked({
            renderer: {
                heading({ tokens, depth }) {
                    return `<h${depth} id="${anchor(plain(tokens))}">${this.parser.parseInline(tokens)}</h${depth}>\n`;
                },
            },
            walkTokens(token) {
                if (token.type === "link" || token.type === "image") token.href = resolveLink(repo, slug, token.href);
            },
        });
        const tokens = marked.lexer(await readFile(path.join(repo, "docs", "guide", `${slug}.md`), "utf8"));
        const title = tokens.find((t) => t.type === "heading" && t.depth === 1);
        const summary = tokens.find((t) => t.type === "paragraph" && t.tokens[0]?.type !== "image");
        if (!title || !summary) throw new Error(`docs/guide/${slug}.md needs a title and an introduction`);
        marked.walkTokens(tokens, marked.defaults.walkTokens);
        const html = marked.parser(tokens).replaceAll("<table>", '<div class="table-wrap"><table>').replaceAll("</table>", "</table></div>");
        guide.push({ slug, title: plain(title.tokens), summary: firstSentence(plain(summary.tokens).replace(/\s+/g, " ")), html });
    }

    const list = async (name) => (await readFile(path.join(repo, "deploy", name), "utf8")).split(/\r?\n/).map((l) => l.trim()).filter((l) => l && !l.startsWith("#"));
    const sdkVersions = await list("sdk-releases.txt");
    if (sdkVersions.length === 0) throw new Error("deploy/sdk-releases.txt lists no version");
    const stableTags = await list("stable-releases.txt");
    await mkdir(path.dirname(outFile), { recursive: true });
    await writeFile(outFile, JSON.stringify({ repository: REPOSITORY, sdkVersions, stableTags, guide }));
}

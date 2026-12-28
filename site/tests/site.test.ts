import { existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, statSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, relative } from "node:path";
import { XMLParser, XMLValidator } from "fast-xml-parser";
import { describe, expect, inject, test } from "vitest";
import { ContentError, LANGS, load, loadPost, type Lang, type Site } from "../lib/content";
import { feed, routes } from "../modules/site";
import { plan, roadmap } from "../lib/roadmap";
import { atlasLayout } from "../lib/layout";
import { issues } from "../content/roadmap";
import { snapshot } from "../lib/issues";

const SITE = join(import.meta.dirname, "..");
const out = inject("out");
const read = (rel: string) => readFileSync(join(out, rel), "utf8");
const langPrefix = (lang: Lang) => (lang === "en" ? "" : `${lang}/`);
const feedItems = (xml: string): Array<{ link: string; pubDate: string }> => {
  const raw = new XMLParser().parse(xml).rss.channel.item;
  if (!raw) return [];
  return Array.isArray(raw) ? raw : [raw];
};
const expectedFeedLinks = (site: Site, lang: Lang): string[] => {
  const baseUrl = String(site.settings.url ?? "").replace(/\/+$/, "");
  const prefix = langPrefix(lang);
  return site.posts.filter((post) => Boolean(post.versions[lang])).map((post) => `${baseUrl}/${prefix}posts/${post.slug}/`);
};
const assertPostPages = (site: Site, hasPage: (route: string) => boolean) => {
  for (const lang of LANGS) {
    const prefix = langPrefix(lang);
    for (const post of site.posts) {
      const route = `/${prefix}posts/${post.slug}/`;
      expect(hasPage(route), `${lang}/${post.slug}`).toBe(Boolean(post.versions[lang]));
    }
  }
};
const assertFeeds = (site: Site, readFeed: (lang: Lang) => string) => {
  for (const lang of LANGS) {
    const prefix = langPrefix(lang);
    const xml = readFeed(lang);
    expect(XMLValidator.validate(xml), `${lang}/feed.xml`).toBe(true);
    const items = feedItems(xml);
    expect(items.map((item) => item.link), `${lang}/feed.xml`).toEqual(expectedFeedLinks(site, lang));
    const pattern = new RegExp(`^https://kaifaty\\.github\\.io/GothicAI/${prefix}posts/[^/]+/$`);
    for (const item of items) {
      expect(item.link).toMatch(pattern);
      expect(item.pubDate).toBeTruthy();
    }
  }
};
const pages = (dir = out): string[] =>
  readdirSync(dir).flatMap((name) => {
    const path = join(dir, name);
    if (statSync(path).isDirectory()) return pages(path);
    return /\.(html|css|xml)$/.test(name) ? [relative(out, path)] : [];
  });

describe("the generated site", () => {
  const site = load(SITE);

  test("every page of available translations is there", () => {
    for (const lang of LANGS) {
      const prefix = langPrefix(lang);
      expect(existsSync(join(out, prefix, "index.html"))).toBe(true);
      expect(existsSync(join(out, prefix, "posts/index.html"))).toBe(true);
      expect(read(prefix + "index.html")).toContain(`href="/GothicAI/${prefix}roadmap/"`);
      expect(read(prefix + "index.html")).toContain(`href="/GothicAI/${prefix}roadmap/#physics"`);
      expect(existsSync(join(out, "atlas/roadmap.js"))).toBe(true);
      const graph = JSON.parse(read("atlas/graph.json"));
      expect(graph.nodes).toHaveLength(roadmap.all.length);
      expect(graph.tickets).toHaveLength(issues.length);
      const map = read(prefix + "roadmap/index.html");
      expect(map).toContain('data-helios="/GothicAI/atlas/roadmap.js"');
      for (const stage of roadmap.all) {
        expect(map).toContain(`id="${stage.id}"`);
        expect(map).toContain(`value="stage:${stage.id}"`);
        expect(map).toContain((stage[lang].title || stage[lang].label).replaceAll("&", "&amp;"));
        for (const path of [stage.source, stage.start]) expect(existsSync(join(SITE, "..", path)), path).toBe(true);
      }
      expect(map.split(`action="${site.settings.repo}/issues/new"`).length - 1).toBe(roadmap.all.length);
      for (const issue of issues) {
        expect(map.split(`id="issue-${issue.number}"`)).toHaveLength(2);
        expect(map).toContain(`href="${site.settings.repo}/issues/${issue.number}"`);
      }
    }
    assertPostPages(site, (route) => existsSync(join(out, route.slice(1), "index.html")));
    expect(existsSync(join(out, "404.html")) && existsSync(join(out, ".nojekyll"))).toBe(true);
    expect(existsSync(join(out, "200.html"))).toBe(false);
    for (const post of site.posts) {
      for (const f of post.media) expect(existsSync(join(out, "media", post.slug, f)), `${post.slug}/${f}`).toBe(true);
      expect(existsSync(join(out, "media", post.slug, "en.md"))).toBe(false);
    }
  });

  test("links live under the base path", () => {
    const html = read("ru/posts/shorts-by-the-agent/index.html");
    expect(html).toMatch(/<style[^>]*>[^<]*--night:/); // the CSS is inlined
    expect(html).not.toContain('rel="stylesheet"');
    expect(html).toContain('src="/GothicAI/media/shorts-by-the-agent/sheet-ru.jpg"'); // relative in the Markdown
    expect(html).toContain('href="/GothicAI/posts/shorts-by-the-agent/"'); // the same post in English
    expect(html).toMatch(/<html\s+lang="ru">/);
  });

  test("the feeds are valid RSS with absolute links for each language's posts", () => {
    assertFeeds(site, (lang) => read(`${langPrefix(lang)}feed.xml`));
    for (const lang of LANGS) {
      expect(feedItems(read(`${langPrefix(lang)}feed.xml`)).length).toBeGreaterThan(0);
    }
  });

  test("the home page shows the conversation and the short, which loads nothing before it is near", () => {
    const html = read("index.html");
    expect(html.match(/class="(?:by-(?:hero|npc) line|line by-(?:hero|npc))"/g)?.length).toBeGreaterThanOrEqual(2);
    expect(html).toContain("by-hero");
    expect(html).toContain("by-npc");
    expect(html).toContain('<source data-src="/GothicAI/static/hero/wrath-en.mp4"');
    expect(html).toContain('preload="none"');
    expect(html).not.toMatch(/<(video|source)[^>]* src=/);
    const ru = read("ru/index.html");
    for (const page of [html, ru]) {
      expect(page).toMatch(/<img class="loop-still" src="[^"]+wrath\.jpg"[^>]+loading="lazy"[^>]*>\s*<video class="loop"/);
    }
    expect(ru).toContain("wrath-ru.mp4");
    expect(ru).toContain("Ксардас");
  });

  test("the home page carries the claim, the steps and the credit", () => {
    const html = read("index.html");
    expect(html).toMatch(/data-words(="")?>Nobody wrote Xardas/);
    expect(html.split('class="step-n"').length - 1).toBe(5);
    expect(html).toContain("<h3>Recognition</h3>");
    expect(html).toContain("Jivat Engine");
    expect(html).toContain('href="https://github.com/Try/OpenGothic">OpenGothic</a>'); // the footer's credit
    expect(html).toContain('content="https://kaifaty.github.io/GothicAI/static/brand/og.jpg"');
    const post = read("posts/blade-hits/index.html");
    expect(post).toContain('aria-current="page"'); // the bar marks the devlog
    expect(post).toContain('class="older"');
    expect(post).toContain('content="https://kaifaty.github.io/GothicAI/media/blade-hits/cover.jpg"');
  });

  test("the illustrations are on the home page, made smaller, and named as such", () => {
    const html = read("index.html");
    expect(html).toMatch(/srcset="\/GothicAI\/_ipx\/w_800&amp;f_avif[^"]*\/static\/art\/panorama\.webp 800w"/); // the first screen
    expect(html).toMatch(/<link rel="preload" as="image" type="image\/avif"[^>]*panorama\.webp[^>]*fetchpriority="high"/);
    expect(html.split("<figure data-reveal").length - 1).toBe(4);
    expect(html).toContain("<figcaption>Miner</figcaption>");
    expect(html).toContain("Illustrations drawn for the site");
    expect(html).toContain("the frames of the game are real takes");
    for (const name of ["panorama", "valley-2", "mage", "miner", "guard", "novice", "hunter", "parchment"]) {
      expect(existsSync(join(out, "static/art", `${name}.webp`)), name).toBe(true);
    }
    for (const img of html.match(/<img [^>]*>/g) ?? []) expect(img, img).toMatch(/ width="\d+" height="\d+"/);
  });

  test("a YouTube short loads nothing from YouTube until it is clicked", () => {
    const html = read("posts/xardas-wrath/index.html");
    const short = html.match(/<div class="short">.*?<\/button><\/div>/s)?.[0] ?? "";
    expect(short).toContain('data-id="OMR5Bi_KGEo"');
    expect(short).toContain("<button");
    expect(short).not.toMatch(/youtube|<video|<iframe/); // the iframe comes from the script on click
  });

  test("a wide YouTube post renders a 16:9 click-to-play frame above the text", () => {
    const html = read("ru/posts/without-daedalus/index.html");
    const wide = html.match(/<div class="short wide">.*?<\/button><\/div>/s)?.[0] ?? "";
    expect(wide).toContain('data-id="Eq3Qk0slZvY"');
    expect(wide).not.toMatch(/youtube|<video|<iframe/);
    expect(read("ru/posts/index.html")).toContain('<span class="badge">Видео</span>');
    expect(read("posts/index.html")).toContain('<span class="badge">Video</span>');
  });

  test("the privacy page is linked from every page", () => {
    for (const prefix of ["", "ru/"]) expect(existsSync(join(out, prefix, "privacy/index.html"))).toBe(true);
    expect(read("index.html")).toContain('href="/GothicAI/privacy/">Privacy</a>');
    expect(read("ru/index.html")).toContain('href="/GothicAI/ru/privacy/">');
    expect(read("privacy/index.html")).toContain('href="https://myaccount.google.com/permissions"');
  });

  test("no script but ours: the head's safety net and the page script", () => {
    for (const rel of pages().filter((p) => p.endsWith(".html"))) {
      const tags = read(rel).match(/<script\b[^>]*>/g) ?? [];
      expect(tags, rel).toEqual(['<script data-hid="js-class">', '<script data-hid="site-js">']);
    }
    expect(readdirSync(join(out, "_nuxt")).filter((f) => f.endsWith(".js"))).toEqual([]);
  });

  test("no font host: the fonts are the site's own", () => {
    for (const rel of pages()) expect(read(rel), rel).not.toMatch(/fonts\.(googleapis|gstatic)\.com/);
    expect(read("index.html")).toMatch(/@font-face\{font-family:"?Cormorant Garamond"?;[^}]*url\(\/GothicAI\/_nuxt\/fonts\//);
    expect(read("index.html")).toMatch(/<link rel="preload" as="font" type="font\/woff2" href="\/GothicAI\/_nuxt\/fonts\//);
  });
});

describe("the content", () => {
  test("one graph links content, technology, open tickets and the full campaign", () => {
    expect(roadmap.final.needs).toEqual(expect.arrayContaining(["visual", "continuity", "living-worlds"]));
    expect(roadmap.get("continuity").needs).toEqual(expect.arrayContaining(["trilogy", "regions"]));
    expect(roadmap.get("living-worlds").needs).toEqual(expect.arrayContaining(["trilogy", "clock", "campaign-save"]));
    expect(roadmap.get("voyage").needs).toContain("irdorath");
    expect(roadmap.index.get("objects")?.needs).toEqual(["models", "geometry"]);
    expect(roadmap.index.get("models")?.needs).toEqual([]);
    expect(roadmap.index.get("geometry")?.needs).toContain("renderer");
    expect(roadmap.index.get("physics")?.unlocks).toContain("physics-stream");
    expect(roadmap.get("districts").status).toBe("prototype");
    expect(roadmap.get("campaign-save").needs).toContain("district-sync");
    expect(roadmap.get("shared-memory").needs).toContain("identity");
    expect(roadmap.get("physics-seams").needs).toContain("region-stream");
    expect(roadmap.remaining.get("mechanics")?.map(s => s.id)).toContain("hero-transfer");
    expect(() => plan([roadmap.final])).toThrow(/Unknown stage/);
    const ticket = (number: number, ...names: string[]) => ({
      number, title: "title", bodyText: "", body: "[Stage](https://kaifaty.github.io/GothicAI/ru/roadmap/#animation)\n\n## Check",
      assignees: { nodes: [] }, labels: { nodes: names.map(name => ({ name })) },
    });
    const data = snapshot([
      ticket(12, "stage:physics", "help wanted"), ticket(14, "stage:physics", "stage:ai"),
      ticket(16, "stage:unknown", "in progress"), ticket(17, "good first issue"),
    ], [{ number: 42, closingIssuesReferences: { nodes: [
      { number: 14, repository: { nameWithOwner: "kaifaty/GothicAI" } },
      { number: 17, repository: { nameWithOwner: "other/project" } },
    ] }, body: "Refs #12. See #17." }]);
    expect(data).toMatchObject([
      { stage: "physics", working: true, help: true, prs: [42] }, { stage: null, working: true, prs: [42] },
      { stage: null, working: true }, { stage: "animation", working: false, beginner: true },
    ]);
    const older = { ...ticket(2070), body: "" };
    expect(snapshot([older, ticket(2070), ticket(2070, "stage:plants")], []).map(i => i.stage))
      .toEqual(["grass", "animation", "plants"]);
    const graph = atlasLayout(data);
    expect(graph.tickets.filter(t => !t.issue.stage).map(t => t.id)).toEqual(["issue-14", "issue-16"]);
    expect(graph.tickets.map(t => t.issue.number)).toEqual([12, 14, 16, 17]);
    expect(graph.edges.filter(edge => edge[2] === "issue")).toHaveLength(2);
    expect(graph.edges).toContainEqual(["animation", "issue-17", "issue"]);
    expect(graph.edges).toContainEqual(["models", "vegetation", "contains"]);
    expect(graph.edges).toContainEqual(["geometry", "objects", "unlocks"]);
    const moved = atlasLayout(snapshot([ticket(17, "stage:mod-travel")], []));
    expect(moved.tickets.map(t => t.id)).toEqual(["issue-17"]);
    expect(moved.edges).toContainEqual(["mod-travel", "issue-17", "issue"]);
    expect(moved.nodes.find(n => n.id === "modkit")?.total).toBe(1);
    expect(moved.nodes.find(n => n.id === "models")?.total).toBe(0);
    expect(graph.nodes.find(n => n.id === "models")?.total).toBe(1);
    expect(roadmap.get("herbs").ancestors).toEqual(["models", "vegetation", "plants"]);
    const draft = { ...ticket(18), body: "[Gothic III › Converter](https://kaifaty.github.io/GothicAI/roadmap/#g3-converter)" };
    expect(snapshot([draft], [])[0]?.stage).toBe("g3-converter");
    expect(roadmap.get("trilogy").children).toEqual(["colony", "notr", "mainland"]);
    for (const [game, id] of Object.entries({ g1: "colony", g2: "notr", g3: "mainland" })) {
      expect(roadmap.get("trilogy").needs).toContain(id);
      expect(roadmap.get(id).needs).toEqual([`${game}-world`, `${game}-rules`, `${game}-story`]);
      expect(roadmap.get(`${game}-world`).needs).toContain(`${game}-base`);
      expect(roadmap.get(`${game}-converter`).needs).toContain(`${game}-sources`);
      expect(roadmap.get(`${game}-base`).needs).toContain(`${game}-converter`);
      expect(roadmap.get(`${game}-remaster`).needs).toContain(`${game}-base`);
    }
    expect(() => plan([{ ...roadmap.final, parent: "final", needs: [] }])).toThrow(/Hierarchy cycle/);
    expect(() => plan([{ ...roadmap.final, needs: ["final"] }])).toThrow(/Dependency cycle/);
    const closed = atlasLayout([]);
    expect(closed.nodes.map(n => n.id).sort()).toEqual(roadmap.all.map(s => s.id).sort());
    expect(closed.tickets).toEqual([]);
    expect(closed.edges.some(edge => edge[2] === "issue")).toBe(false);
    expect(closed.nodes.every(n => n.total === 0)).toBe(true);
  });

  test("a post needs its front matter", () => {
    const post = join(mkdtempSync(join(tmpdir(), "site-")), "2026-10-13-oops");
    mkdirSync(post);
    writeFileSync(join(post, "en.md"), '+++\ntitle = "x"\n+++\ntext');
    expect(() => loadPost(post)).toThrow(/summary/);
    writeFileSync(join(post, "en.md"), '+++\ntitle = "x"\nsummary = "y"\ndate = 2026-10-13T10:00:00\n+++\n');
    expect(() => loadPost(post)).toThrow(ContentError);
    expect(() => loadPost(post)).toThrow(/time zone/);
    writeFileSync(join(post, "en.md"), '+++\ntitle = "x"\nsummary = "y"\ndate = 2026-10-13T10:00:00+03:00\n+++\nok');
    expect(loadPost(post).slug).toBe("oops");
    writeFileSync(join(post, "en.md"), '+++\ntitle = "x"\nsummary = "y"\ndate = 2026-10-13T10:00:00+03:00\ncover = "c.jpg"\n+++\n');
    expect(() => loadPost(post)).toThrow(/no cover c\.jpg/);
  });

  test("a post with only en.md gets only English page and RSS entry until ru.md is added", () => {
    const root = mkdtempSync(join(tmpdir(), "site-translations-"));
    try {
      const postDir = join(root, "content", "posts", "2026-12-17-en-only");
      mkdirSync(postDir, { recursive: true });
      writeFileSync(join(root, "content", "home.toml"), readFileSync(join(SITE, "content", "home.toml"), "utf8"));
      writeFileSync(
        join(postDir, "en.md"),
        '+++\ntitle = "English only"\nsummary = "Published in English first."\ndate = 2026-12-17T12:00:00+03:00\n+++\nHello.',
      );

      const enOnly = load(root);
      expect(enOnly.posts.map((p) => p.slug)).toEqual(["en-only"]);
      expect(enOnly.posts[0]!.versions.en).toBeDefined();
      expect(enOnly.posts[0]!.versions.ru).toBeUndefined();

      const enOnlyRoutes = new Set(routes(enOnly));
      expect(enOnlyRoutes.has("/posts/en-only/")).toBe(true);
      expect(enOnlyRoutes.has("/ru/posts/en-only/")).toBe(false);
      assertPostPages(enOnly, (route) => enOnlyRoutes.has(route));
      assertFeeds(enOnly, (lang) => feed(enOnly, lang));
      expect(feedItems(feed(enOnly, "en")).map((item) => item.link)).toEqual([
        "https://kaifaty.github.io/GothicAI/posts/en-only/",
      ]);
      expect(feedItems(feed(enOnly, "ru"))).toEqual([]);

      writeFileSync(
        join(postDir, "ru.md"),
        '+++\ntitle = "С переводом"\nsummary = "Перевод добавлен позже."\ndate = 2026-12-17T12:00:00+03:00\n+++\nПривет.',
      );

      const translated = load(root);
      expect(translated.posts[0]!.versions.en).toBeDefined();
      expect(translated.posts[0]!.versions.ru).toBeDefined();

      const translatedRoutes = new Set(routes(translated));
      expect(translatedRoutes.has("/posts/en-only/")).toBe(true);
      expect(translatedRoutes.has("/ru/posts/en-only/")).toBe(true);
      assertPostPages(translated, (route) => translatedRoutes.has(route));
      assertFeeds(translated, (lang) => feed(translated, lang));
      expect(feedItems(feed(translated, "en")).map((item) => item.link)).toEqual([
        "https://kaifaty.github.io/GothicAI/posts/en-only/",
      ]);
      expect(feedItems(feed(translated, "ru")).map((item) => item.link)).toEqual([
        "https://kaifaty.github.io/GothicAI/ru/posts/en-only/",
      ]);
    } finally {
      rmSync(root, { recursive: true, force: true });
    }
  });
});

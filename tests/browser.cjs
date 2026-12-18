// Optional end-to-end check. Uses Playwright and the generated HTML file offline.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { pathToFileURL } = require("node:url");
const { execFileSync, spawnSync } = require("node:child_process");
const engine = process.env.BROWSER_ENGINE || "chromium";
const browserType = require("playwright")[engine];

async function exercise() {
    const html = path.resolve(process.argv[2] || "out/epublint.html");
    const cli = path.resolve(process.argv[3] || "build/epublint");
    const temp = fs.mkdtempSync(path.join(os.tmpdir(), "epublint-browser-"));
    const browser = await browserType.launch();
    try {
        const context = await browser.newContext({ offline: engine !== "webkit", viewport: { width: 1280, height: 850 } });
        const bad = [];
        context.on("request", request => {
            if (!/^(blob|file|data):/.test(request.url())) bad.push(request.url());
        });
        // WebKit's offline mode blocks local file: and blob: URLs too.
        // Deny all HTTP(S) requests and record any attempt as a failure.
        await context.route(/^https?:/, route => route.abort());
        const page = await context.newPage();
        page.setDefaultTimeout(8000);
        page.on("pageerror", error => bad.push(error.message));
        page.on("console", message => { if (message.type() === "error") bad.push(message.text()); });
        const screenshot = async name => {
            if (process.env.SCREENSHOTS) await page.screenshot({
                fullPage: true, path: path.join(process.env.SCREENSHOTS, name + ".png")
            });
        };
        const report = async () => {
            const waiting = page.waitForEvent("download");
            await page.click("#save");
            const download = await waiting;
            return JSON.parse(fs.readFileSync(await download.path(), "utf8"));
        };
        const authorReport = async () => {
            const waiting = page.waitForEvent("download");
            await page.click("#save-text");
            const download = await waiting;
            assert.match(download.suggestedFilename(), /\.epublint\.txt$/);
            return fs.readFileSync(await download.path(), "utf8");
        };
        const compare = async (bytes, name, options = []) => {
            const file = path.join(temp, "test.epub");
            fs.writeFileSync(file, bytes);
            const native = spawnSync(cli, [...options, "--json", "-", "--", file]);
            assert.ok([0, 1].includes(native.status));
            await page.waitForSelector("#results");
            assert.equal(await page.textContent("#filename"), name);
            assert.deepEqual(await report(), JSON.parse(native.stdout));
        };

        await page.goto(pathToFileURL(html).href);
        assert.equal(await page.getAttribute("footer a", "href"), "https://bookshiftstudio.com");
        assert.equal(await page.getAttribute("footer a", "rel"), "noreferrer");
        await screenshot("start");
        for (const [button, dialog] of [["help", "about"], ["licenses", "notices"]]) {
            await page.click("#" + button);
            await page.click("#" + dialog + " .close");
            assert.equal(await page.isVisible("#" + dialog), false);
        }
        const demo = fs.readFileSync(html, "utf8").match(/atob\("([A-Za-z0-9+/=]+)"\)/);
        // Shared targets across renditions can have different candidates.
        assert.ok(await page.evaluate(() => {
            const issue = { ID: "RSC-007", severity: "ERROR", targetPath: "A", message: "missing", locations: [] };
            const suggested = { ...issue, suggestion: "a" };
            return [[issue, suggested], [suggested, issue]].every(group =>
                cards(group).length === 1 && !cards(group)[0].querySelector(".suggestion"));
        }));
        await page.click("#demo");
        await compare(Buffer.from(demo[1], "base64"), "broken-link-sample.epub");
        assert.equal(await page.textContent("#outcome"), "Invalid");
        assert.match(await page.textContent("#issues"), /RSC-012/);
        assert.match(await page.textContent("#issues .suggestion"), /start/);
        assert.equal(await page.locator("#issues .excerpt").count(), 0);
        for (const [lang, word] of [["es", "después"], ["de", "Zieldokument"], ["fr", "identifiant"]]) {
            await page.selectOption("#language", lang);
            assert.equal(await page.getAttribute("#issues .tip", "lang"), lang);
            assert.ok((await page.textContent("#issues .tip")).includes(word));
        }
        await page.selectOption("#language", "en");
        assert.match(await page.textContent("#issues .tip"), /Check the part after/);
        assert.match(await page.getAttribute("#issues .tip a", "href"), /^https:\/\/html\.spec\.whatwg\.org\//);
        await screenshot("findings");
        await page.click('[data-filter="warnings"]');
        assert.ok(await page.isVisible("#no-matches"));
        await page.click('[data-filter="errors"]');
        assert.ok(await page.isVisible("#issues li"));
        await page.fill("#search", "unknown-search");
        assert.ok(await page.isVisible("#no-matches"));
        await page.selectOption("#language", "fr");
        const text = await authorReport();
        assert.match(text, /broken-link-sample.epub/);
        assert.match(text, /Invalid\nFix the error/);
        assert.match(text, /RSC-012/);
        assert.match(text, /Possible ID +start/);
        assert.match(text, /nav.xhtml · line 3, column 36/);
        assert.match(text, /identifiant/);
        await page.selectOption("#language", "en");
        await page.fill("#search", "rsc-012");
        assert.ok(await page.isVisible("#issues li"));
        await page.click("#reset");

        await page.setViewportSize({ width: 375, height: 790 });
        await screenshot("mobile");
        await page.setInputFiles("#file", { name: "other.txt", mimeType: "text/plain", buffer: Buffer.from("x") });
        assert.ok(await page.isVisible("#notice"));
        const mimeType = "application/epub+zip";
        const valid = execFileSync(process.env.PYTHON || "python3",
            ["-c", "import books,sys; sys.stdout.buffer.write(books.pack(books.book()))"], { cwd: __dirname });
        const encrypted = execFileSync(process.env.PYTHON || "python3",
            ["-c", "import books,sys; sys.stdout.buffer.write(books.pack(books.encrypted()))"], { cwd: __dirname });
        await page.setInputFiles("#file", { name: "encrypted.epub", mimeType, buffer: encrypted });
        await compare(encrypted, "encrypted.epub");
        assert.equal(await page.textContent("#outcome"), "Check incomplete");
        assert.equal(await page.textContent("#errors"), "0");
        assert.match(await authorReport(), /Check incomplete/);
        assert.match(await page.textContent("#details"), /couldn’t finish/);
        await page.click("#reset");
        const repeated = execFileSync(process.env.PYTHON || "python3", ["-c", [
            "from books import *",
            "import sys",
            "b = book()",
            "b[CHAPTER] = b[CHAPTER].replace('</body>', '<p><a href=\"#strat\">private &amp; local</a></p>' * 80 + '</body>')",
            "sys.stdout.buffer.write(pack(b))"
        ].join("\n")], { cwd: __dirname });
        await page.check("#excerpts");
        await page.setInputFiles("#file", { name: "links.epub", mimeType, buffer: repeated });
        await compare(repeated, "links.epub");
        assert.equal(await page.locator("#issues li").count(), 1);
        assert.equal(await page.textContent("#errors"), "80");
        const allLinks = await authorReport();
        assert.equal((allLinks.match(/RSC-012/g) || []).length, 1);
        assert.equal((allLinks.match(/chapter\.xhtml · line/g) || []).length, 80);
        assert.doesNotMatch(allLinks, /private|<p>/);
        await page.click("#issues summary");
        assert.equal(await page.locator("#issues .location").count(), 80);
        assert.match(await page.locator("#issues .excerpt").first().textContent(), /private &amp; local/);
        assert.ok(await page.evaluate(() => document.body.scrollWidth <= window.innerWidth));
        await page.click("#reset");
        assert.ok(!await page.isChecked("#excerpts"));
        const untrusted = 'test <img src=x> 文本.EPUB';
        await page.setInputFiles("#file", { name: untrusted, mimeType, buffer: valid });
        await compare(valid, untrusted);
        assert.equal(await page.textContent("#outcome"), "Valid");
        assert.equal(await page.locator("#filename img").count(), 0);
        assert.ok(await page.evaluate(() => document.body.scrollWidth <= window.innerWidth));
        assert.ok(!await page.isVisible("#audit-note"));
        await screenshot("mobile-result");
        await page.click("#reset");
        await page.check("#accessibility");
        await page.check("#excerpts");
        await page.setInputFiles("#file", { name: "audit.epub", mimeType, buffer: valid });
        await compare(valid, "audit.epub", ["--accessibility"]);
        assert.equal(await page.textContent("#outcome"), "Accessibility errors");
        assert.match(await page.textContent("#audit-note"), /3 errors, 6 warnings/);
        assert.equal(await page.locator("#issues li").filter({ hasText: "A11Y-005" }).count(), 1);
        assert.equal(await page.locator("#issues li").filter({ hasText: "A11Y-005" }).locator(".location").count(), 2);
        assert.match(await page.textContent("#audit-note"), /1 question for review/);
        assert.ok(await page.isVisible(".excerpt"));
        await page.click("#review-filter");
        assert.equal(await page.locator("#issues li:visible").count(), 1);
        assert.match(await page.textContent("#issues li:visible"), /A11Y-018/);
        assert.ok(await page.evaluate(() => document.body.scrollWidth <= window.innerWidth));
        const audit = await authorReport();
        assert.match(audit, /1 question for review/);
        assert.match(audit, /A11Y-018/);
        await screenshot("audit");
        await page.click("#reset");
        assert.ok(!await page.isChecked("#excerpts"));
        await page.uncheck("#accessibility");
        await page.evaluate(() => {
            const transfer = new DataTransfer();
            transfer.items.add(new File(["PK"], "truncated.epub"));
            document.dispatchEvent(new DragEvent("drop", { dataTransfer: transfer }));
        });
        await compare(Buffer.from("PK"), "truncated.epub");
        assert.equal(await page.textContent("#outcome"), "Check incomplete");
        await page.evaluate(() => {
            document.querySelector("#demo").click();
            document.querySelector("#cancel").click();
        });
        assert.ok(await page.isVisible("#start"));
        assert.deepEqual(bad, []);
        console.log(engine, "offline browser passed. 6 matching reports, no network requests or page errors.");
    } finally {
        await browser.close();
        fs.rmSync(temp, { recursive: true, force: true });
    }
}

exercise().catch(error => { console.error(error); process.exitCode = 1; });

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
        const context = await browser.newContext({ offline: true, viewport: { width: 1280, height: 850 } });
        const bad = [];
        context.on("request", request => {
            if (!/^(blob|file|data):/.test(request.url())) bad.push(request.url());
        });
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
        const compare = async (bytes, name) => {
            const file = path.join(temp, "test.epub");
            fs.writeFileSync(file, bytes);
            const native = spawnSync(cli, ["--json", "-", "--", file]);
            assert.ok([0, 1].includes(native.status));
            await page.waitForSelector("#results");
            assert.equal(await page.textContent("#filename"), name);
            assert.deepEqual(await report(), JSON.parse(native.stdout));
        };

        await page.goto(pathToFileURL(html).href);
        await screenshot("start");
        for (const [button, dialog] of [["help", "about"], ["licenses", "notices"]]) {
            await page.click("#" + button);
            await page.click("#" + dialog + " .close");
            assert.equal(await page.isVisible("#" + dialog), false);
        }
        const demo = fs.readFileSync(html, "utf8").match(/atob\("([A-Za-z0-9+/=]+)"\)/);
        await page.click("#demo");
        await compare(Buffer.from(demo[1], "base64"), "broken-link-sample.epub");
        assert.match(await page.textContent("#issues"), /RSC-012/);
        await screenshot("findings");
        await page.click('[data-filter="warnings"]');
        assert.ok(await page.isVisible("#no-matches"));
        await page.click('[data-filter="errors"]');
        assert.ok(await page.isVisible("#issues li"));
        await page.fill("#search", "unknown-search");
        assert.ok(await page.isVisible("#no-matches"));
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
        const untrusted = 'test <img src=x> 文本.EPUB';
        await page.setInputFiles("#file", { name: untrusted, mimeType, buffer: valid });
        await compare(valid, untrusted);
        assert.equal(await page.textContent("#outcome"), "No issues found");
        assert.equal(await page.locator("#filename img").count(), 0);
        assert.ok(await page.evaluate(() => document.body.scrollWidth <= window.innerWidth));
        await screenshot("mobile-result");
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
        console.log(engine, "offline browser passed. 3 matching reports, no network requests or page errors.");
    } finally {
        await browser.close();
        fs.rmSync(temp, { recursive: true, force: true });
    }
}

exercise().catch(error => { console.error(error); process.exitCode = 1; });

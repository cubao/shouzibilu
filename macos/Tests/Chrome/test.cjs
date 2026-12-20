// GPL-3.0. Opt-in desktop test for the installed IMK service. Playwright
// checks DOM results, while native events exercise the actual input method.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const { execFileSync } = require("node:child_process");
const { pathToFileURL } = require("node:url");
const { chromium } = require(process.env.E2E_PLAYWRIGHT
  ? path.resolve(process.env.E2E_PLAYWRIGHT, "playwright") : "playwright");
const driver = process.argv[2];
const testMenu = process.env.SZB_CHROME_MENU === "1";
const fixture = pathToFileURL(path.resolve(__dirname, "../fields.html")).href;
const delay = ms => new Promise(resolve => setTimeout(resolve, ms));

async function run(profile) {
  const context = await chromium.launchPersistentContext(profile, {
    channel: "chrome", headless: false, viewport: { width: 800, height: 740 },
    args: ["--disable-background-networking", "--disable-sync", "--no-first-run",
      "--no-default-browser-check", "--window-size=880,855"],
  });
  try {
    const page = context.pages()[0];
    await page.goto(fixture);
    await page.bringToFront();
    const processes = execFileSync("/bin/ps", ["-axo", "pid,args"], { encoding: "utf8" })
      .split("\n").filter(line => line.includes("--user-data-dir=" + profile)
        && line.includes("/Google Chrome.app/Contents/MacOS/Google Chrome "));
    assert.equal(processes.length, 1, "Need exactly one isolated test browser");
    const pid = processes[0].trim().split(/\s+/)[0];
    let field;
    const native = async (...keys) => {
      assert.equal(page.url(), fixture);
      assert(await page.evaluate(id => document.hasFocus() && document.activeElement.id === id,
        field), "Test field lost focus");
      return execFileSync(driver, [pid, ...keys], { encoding: "utf8", timeout: 6000 }).trim();
    };
    const checkPanel = async state => {
      for (let retry = 0; retry < 20; ++retry) {
        await delay(60);
        if (await native("panel") === state) return;
      }
      throw Error("Expected the Vim panel to be " + state);
    };
    const value = () => page.locator("#" + field).evaluate(el => el.value ?? el.innerHTML);
    const open = async (id, caret, selected = 0, text, trigger = "C-V") => {
      field = id;
      await page.reload();
      const el = page.locator("#" + id);
      if (text !== undefined) await el.evaluate((e, s) => { e.value = s; }, text);
      await el.click();
      await el.evaluate((e, n) => {
        if (e.isContentEditable) getSelection().collapse(e.firstChild, n);
        else e.setSelectionRange(n, n);
      }, caret);
      await delay(250);
      // Real navigation publishes the new DOM selection to Chromium's IMK cache.
      await native("Right", "Left", ...Array(selected).fill("Select"));
      await delay(150);
      assert.equal(await native("panel"), "closed");
      await native(trigger);
      await checkPanel("open");
    };
    const edit = async (keys, expected, save = ["C-Enter"]) => {
      const before = await value();
      await native(...keys);
      await delay(100);
      assert.equal(await value(), before, "Vim input reached the field before save");
      assert.equal(await native("panel"), "open");
      await native(...save);
      await checkPanel("closed");
      assert.equal(await value(), expected);
    };

    await open("i", 3);
    // Switch back to Chinese. Escape should cancel "n" as a preedit
    // without leaving a second Latin character or learning a candidate.
    await edit(["i", "Shift", "x", "Control", "n", "Esc", "Esc"],
      "😀汉x字abc", [":", "w", "q", "Enter"]);
    await open("i", 3);
    await edit(["/", "Control", "b", "Enter", "x"], "😀汉字ac");
    await open("t", 7);
    await edit(["i", "Control", "x", "Esc"], "alpha\n一x二三\nlast");
    await open("t", 7, 2);
    await edit(["C-n", "x", "C-n", "G", "A", "X", "Esc"], "alpha\n一三\nlastX");
    if (testMenu) {
      await open("t", 7, 2, undefined, "menu");
      await edit(["C-p", "G", "A", "X", "Esc"], "alpha\n一二三\nlastX", ["saveButton"]);
      console.log("OK: input menu, reverse scope switch, save button");
    }
    await open("r", 0);
    await edit(["l", "l", "l", "a", "X", "Esc"], "前面<b>加粗X文字</b>后面");
    await open("t", 0, 0, "");
    await edit(["i", "X", "Esc"], "X");
    const left = "a".repeat(250), right = "b".repeat(270);
    await open("t", 251, 0, left + "一二三" + right);
    await edit(["x"], left + "一三" + right);
    await open("t", 1, 0, "一二三" + right);
    await edit(["x"], "一三" + right);
    await open("i", 3);
    await edit(["x"], "😀汉字abc", [":", "q", "!", "Enter"]);
    console.log("OK: Chrome IMK, modifier taps, UTF-16, scopes, delayed saves, bold text, cancel");
  } finally {
    await context.close();
  }
}

const profile = fs.mkdtempSync(path.join(os.tmpdir(), "szb-chrome-"));
run(profile).catch(error => {
  console.error(error);
  process.exitCode = 1;
}).finally(() => fs.rmSync(profile, { recursive: true, force: true }));

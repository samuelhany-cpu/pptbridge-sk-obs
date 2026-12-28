// Exercise the actual embedded Windows PowerShell live-worker protocol with a
// deterministic PowerPoint object model substitute. No Office install required.
// Native C++ compilation and OBS runtime checks are separate CI steps.
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { mkdtemp, readFile, writeFile, rm } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { createInterface } from "node:readline";

const source = await readFile("native-plugin/src/presentation_document_win.cpp", "utf8");
const parts = [...source.matchAll(/R"POWERSHELL\(([\s\S]*?)\)POWERSHELL"/g)];
assert(parts.length >= 2, "embedded script missing");
const script = parts.map(m => m[1]).join("");
const anchor = 'if ($Mode -eq "live-worker") {';
assert.equal(script.split(anchor).length, 2);
const mock = String.raw`
$testView = [pscustomobject]@{ CurrentShowPosition = 1; ClickIndex = 0; ClickCount = 1 }
$testView | Add-Member ScriptMethod GetClickIndex { return $this.ClickIndex }
$testView | Add-Member ScriptMethod GetClickCount { return $this.ClickCount }
$testView | Add-Member ScriptMethod Next {
  if ($this.ClickIndex -lt $this.ClickCount) { $this.ClickIndex++ }
  else { $this.CurrentShowPosition++; $this.ClickIndex = 0 }
}
$testView | Add-Member ScriptMethod Previous { $this.CurrentShowPosition--; $this.ClickIndex = 0 }
$testView | Add-Member ScriptMethod GotoSlide { param($index) $this.CurrentShowPosition = $index; $this.ClickIndex = 0 }
$testPlayer = [pscustomobject]@{ State = 3; CurrentPosition = 0.0 }
$testPlayer | Add-Member ScriptMethod Play { $this.State = 1 }
$testView | Add-Member ScriptMethod Player { param($id) return $script:testPlayer }
$testMedia = [pscustomobject]@{
  Id = 12; MediaType = 2; Type = 16;
  AnimationSettings = [pscustomobject]@{ PlaySettings = [pscustomobject]@{ PlayOnEntry = $false } }
}
$testSlides = [pscustomobject]@{ Count = 3 }
$testSlides | Add-Member ScriptMethod Item {
  param($position)
  if ($position -eq 2) { return [pscustomobject]@{ Shapes = @($script:testMedia) } }
  return [pscustomobject]@{ Shapes = @() }
}
$testDeck = [pscustomobject]@{
  FullName = "C:\Test Folder\Presentation-$([char]0x0633).pptx";
  Name = "Presentation-$([char]0x0633).pptx";
  Slides = $testSlides;
  PageSetup = [pscustomobject]@{ SlideWidth = 720.0; SlideHeight = 540.0 }
}
$testWindow = [pscustomobject]@{
  Presentation = $testDeck; View = $testView; Left = 10.0; Top = 20.0;
  Width = 720.0; Height = 540.0
}
$testApp = [pscustomobject]@{ Presentations = @($testDeck); SlideShowWindows = @($testWindow); Visible = 0 }
function Get-PPTBridgeApp([bool]$CreateIfMissing) { return $script:testApp }
`;
const dir = await mkdtemp(join(tmpdir(), "pptbridge-live-worker-"));
let child;
try {
  const path = join(dir, "worker.ps1");
  await writeFile(path, "\ufeff" + script.replace(anchor, mock + "\n" + anchor), "utf8");
  child = spawn("powershell.exe", [
    "-NoLogo", "-NoProfile", "-NonInteractive", "-STA", "-ExecutionPolicy",
    "Bypass", "-File", path, "-Mode", "live-worker"
  ], { stdio: ["pipe", "pipe", "pipe"], windowsHide: true });
  const lines = [];
  let wake = null;
  let stderr = "";
  let exited = false;
  let spawnError = null;
  child.stderr.setEncoding("utf8");
  child.stderr.on("data", chunk => { stderr += chunk; });
  child.on("error", error => { spawnError = error; wake?.(); });
  child.on("exit", () => { exited = true; wake?.(); });
  createInterface({ input: child.stdout, crlfDelay: Infinity }).on("line", line => {
    lines.push(line);
    wake?.();
  });
  async function readLine() {
    const deadline = Date.now() + 15000;
    while (!lines.length) {
      if (spawnError) throw spawnError;
      if (exited) throw new Error("Worker exited: " + stderr);
      const remaining = deadline - Date.now();
      if (remaining <= 0) throw new Error("Worker timed out: " + stderr);
      await new Promise(resolve => {
        const timer = setTimeout(() => { wake = null; resolve(); }, remaining);
        wake = () => { clearTimeout(timer); wake = null; resolve(); };
      });
    }
    return lines.shift();
  }
  assert.equal(await readLine(), "PPTBRIDGE_WORKER_READY");
  const deck = "C:\\Test Folder\\Presentation-\u0633.pptx";
  const pid = child.pid;
  async function command(mode, target = 1, deckPath = deck, expectedExit = 0) {
    const started = performance.now();
    child.stdin.write(mode + "|" + target + "|" + deckPath + "\n");
    const result = [];
    for (;;) {
      const line = await readLine();
      if (line.startsWith("PPTBRIDGE_WORKER_END|")) {
        assert.equal(line, "PPTBRIDGE_WORKER_END|" + expectedExit, result.join("\n"));
        break;
      }
      result.push(line);
    }
    assert.equal(child.pid, pid);
    console.log(mode + " warm request: " + Math.round(performance.now() - started) + " ms");
    return result;
  }
  async function slide(mode, expected, target = 1, deckPath = deck) {
    const output = await command(mode, target, deckPath);
    assert(output.includes("OK"), output.join("\n"));
    assert(output.includes("SLIDE|" + expected), output.join("\n"));
    return output;
  }

  assert((await slide("live-start", 1)).includes("RUNNING|1"));
  await slide("next", 1); // click build
  await slide("next", 2); // advance
  await slide("next", 2); // click build
  await slide("next", 2); // manually triggered embedded media
  await slide("next", 3); // advance after media
  await slide("next", 3); // final slide click build
  await slide("next", 3); // must not exit or advance past end
  await slide("previous", 2);
  await slide("goto", 1, 1);
  await slide("last", 3);
  assert((await slide("live-state", 0, 1, "C:\\Other.pptx")).includes("RUNNING|0"));
  assert((await slide("live-state", 3)).some(line => line.startsWith("TITLE|Presentation-\u0633")));
  await command("export", 1, deck, 1); // worker must reject non-live work
  await slide("first", 1); // recover without re-launching
  assert.equal(stderr, "", stderr);
  child.stdin.end();
  const exit = await new Promise(resolve => {
    if (child.exitCode !== null) resolve(child.exitCode);
    else child.once("exit", resolve);
  });
  assert.equal(exit, 0);
  console.log("Reusable live worker: path isolation, click builds, media, last slide, navigation, error recovery, EOF exit PASS");
} finally {
  if (child && child.exitCode === null) child.kill();
  await rm(dir, { recursive: true, force: true });
}

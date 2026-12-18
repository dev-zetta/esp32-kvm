import {readFileSync} from "node:fs";
import {createHash} from "node:crypto";
import {join} from "node:path";
import assert from "node:assert/strict";

const binary = readFileSync(process.argv[2]);
for (const role of ["master", "receiver", "bluetooth"]) {
  const dir = join("/work/dist/firmware", role);
  const manifest = readFileSync(join(dir, "manifest.json"));
  const meta = JSON.parse(manifest);
  assert.equal(meta.role, role);
  assert.equal(meta.segments.length, 3);
  assert(binary.includes(manifest), "Missing firmware manifest for " + role);
  for (const {file, sha256} of meta.segments) {
    assert.match(file, /^[a-zA-Z0-9._-]+\.bin$/);
    const data = readFileSync(join(dir, file));
    assert.equal(createHash("sha256").update(data).digest("hex"), sha256);
    assert(binary.includes(data), "Missing firmware segment " + file);
  }
  console.log("Embedded", role, meta.version, meta.segments[2].sha256);
}

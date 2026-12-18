// Bundle in memory. Publish new assets first and replace the HTML entry point last.
import { build } from 'vite';
import { mkdir, readFile, rename, rm, writeFile } from 'node:fs/promises';
import { dirname, join, resolve } from 'node:path';
import { randomUUID } from 'node:crypto';

const root = resolve('dist');
const manifest = join(root, '.outputs.json');
async function existing(file) {
  try { return await readFile(file); }
  catch (error) { if (error.code !== 'ENOENT') throw error; }
}
async function publish(file, bytes) {
  const data = Buffer.from(bytes);
  if ((await existing(file))?.equals(data)) return;
  await mkdir(dirname(file), {recursive: true});
  const tmp = file + '.' + randomUUID() + '.tmp';
  try {
    await writeFile(tmp, data);
    await rename(tmp, file);
  } finally { await rm(tmp, {force:true}); }
}
const previous = JSON.parse((await existing(manifest))?.toString() ?? '[]');
const result = await build({build: {write:false, emptyOutDir:false}});
const outputs = [result].flat().flatMap(bundle => bundle.output);
const files = outputs.map(output => output.fileName).sort();
for (const part of outputs.sort((a,b) => Number(a.fileName === 'index.html') - Number(b.fileName === 'index.html'))) {
  await publish(join(root, part.fileName), part.type === 'asset' ? part.source : part.code);
}
await publish(manifest, JSON.stringify(files));
for (const old of previous) {
  if (/^assets\/[\w.-]+-[\w-]{8,}\.\w+$/.test(old) && !files.includes(old)) {
    await rm(join(root, old), {force:true});
  }
}

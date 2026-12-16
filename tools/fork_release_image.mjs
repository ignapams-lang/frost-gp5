// Stage a fork release image (frost-screen-YYYYMMDD, asset Frost_GP5_screen_YYYYMMDD.bin) for
// tools/prepare_pages.mjs, which wants Frost_GP5_<version>.bin and a matching SHA256SUMS.txt.
// Checks the asset against the release's SHA256SUMS.txt, reads the version the image carries,
// and writes the renamed copy and its own checksum file to OUT. Local files only.
//   node tools/fork_release_image.mjs IMAGE SHA256SUMS OUT   -> prints the version
import { readFile, writeFile, mkdir } from 'node:fs/promises';
import path from 'node:path';
import { createHash, webcrypto } from 'node:crypto';
import { identifyVerified } from '../web/firmware.js';
globalThis.crypto ??= webcrypto;

export async function stageForkImage(image, sums, out) {
  const bytes = new Uint8Array(await readFile(image));
  const sha = createHash('sha256').update(bytes).digest('hex');
  const name = path.basename(image);
  const row = (await readFile(sums, 'utf8')).split(/\r?\n/).map(x => x.trim().match(/^([0-9a-f]{64}) [ *](.+)$/i))
    .find(m => m && m[2] === name);
  if (!row) throw new Error(`${name} is not listed in ${path.basename(sums)}`);
  if (row[1].toLowerCase() !== sha) throw new Error(`${name} does not match its published SHA-256`);
  const { id } = await identifyVerified(bytes);
  if (id.kind !== 'frost' || !/^\d+\.\d+\.\d+(?:-beta\.\d+)?$/.test(id.version) || id.lines.map(x => x.name).join(',') !== 'dsp,dsp-data,app')
    throw new Error('Not a Frost image with dsp, dsp-data and app sections');
  await mkdir(out, { recursive: true });
  const staged = `Frost_GP5_${id.version}.bin`;
  await writeFile(path.join(out, staged), bytes);
  await writeFile(path.join(out, 'SHA256SUMS.txt'), `${sha}  ${staged}\n`);
  return id.version;
}

if (import.meta.url === new URL(`file://${path.resolve(process.argv[1] || '')}`).href) {
  if (process.argv.length !== 5) { console.error('Usage: node tools/fork_release_image.mjs IMAGE SHA256SUMS OUT'); process.exit(2); }
  stageForkImage(process.argv[2], process.argv[3], process.argv[4]).then(v => process.stdout.write(v + '\n'), e => { console.error(e.message); process.exit(1); });
}

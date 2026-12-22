// node scan.js <exe> <patterns.json> — static sig scan of a PE image; writes reports/offsets_report.json
const fs = require('fs');
const path = require('path');
const buf = fs.readFileSync(process.argv[2]);
const db = JSON.parse(fs.readFileSync(process.argv[3], 'utf8'));
const u16 = o => buf.readUInt16LE(o), u32 = o => buf.readUInt32LE(o);
const pe = u32(0x3c);
const nsec = u16(pe + 6), optsz = u16(pe + 20), opt = pe + 24;
const secs = [];
for (let i = 0; i < nsec; i++) {
  const o = opt + optsz + i * 40;
  secs.push({
    name: buf.toString('ascii', o, o + 8).replace(/\0+$/, ''),
    va: u32(o + 12), vs: u32(o + 8), rs: u32(o + 16), rp: u32(o + 20),
  });
}
const off2rva = off => { for (const s of secs) if (off >= s.rp && off < s.rp + s.rs) return off - s.rp + s.va; return null; };

function compile(sig) {
  const parts = sig.trim().split(/\s+/);
  const bytes = new Uint8Array(parts.length), mask = new Uint8Array(parts.length);
  parts.forEach((p, i) => { if (p === '?' || p === '??') { mask[i] = 0; } else { bytes[i] = parseInt(p, 16); mask[i] = 1; } });
  return { bytes, mask };
}
function find(sig, limit = 8) {
  const { bytes, mask } = compile(sig);
  const hits = [];
  for (const s of secs) {
    if (!(s.rs > 0)) continue; // skip virtual-only (.themida zeros) — game exe has all raw, but be safe
    const data = buf.subarray(s.rp, s.rp + s.rs);
    const max = data.length - bytes.length;
    outer: for (let i = 0; i <= max; i++) {
      for (let j = 0; j < bytes.length; j++) if (mask[j] && data[i + j] !== bytes[j]) continue outer;
      hits.push({ rva: s.va + i, section: s.name, fileOff: s.rp + i });
      if (hits.length >= limit) return hits;
    }
  }
  return hits;
}

const report = { image: path.basename(process.argv[2]), scanned: new Date().toISOString(), total: db.patterns.length, found: 0, unique: 0, multi: 0, missing: [], results: [] };
for (const p of db.patterns) {
  const hits = find(p.sig);
  const r = { name: p.name, matches: hits.length, rva: hits.length ? hits[0].rva : null, section: hits.length ? hits[0].section : null };
  if (!hits.length) { report.missing.push(p.name); }
  else { report.found++; if (hits.length === 1) report.unique++; else { report.multi++; r.other_rvas = hits.slice(1).map(h => h.rva); } }
  report.results.push(r);
}
const outPath = path.join(path.dirname(process.argv[3]), '..', 'reports', 'offsets_report.json');
fs.writeFileSync(outPath, JSON.stringify(report, null, 2));
console.log(`${report.found}/${report.total} found, ${report.unique} unique, ${report.multi} multi-match`);
if (report.missing.length) console.log('missing: ' + report.missing.join(', '));
for (const r of report.results.filter(r => r.matches > 1)) console.log(`multi: ${r.name} @ ${r.other_rvas.map(x => '0x' + x.toString(16)).join(', ')}`);
console.log('report -> ' + outPath);

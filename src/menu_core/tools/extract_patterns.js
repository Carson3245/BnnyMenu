// node extract_patterns.js <Pointers.cpp> <out.json> — pulls Pattern<"sig">("name") entries into the offset DB
const fs = require('fs');
const src = fs.readFileSync(process.argv[2], 'utf8');
const out = { source: 'YimMenuV2 src/game/pointers/Pointers.cpp', license: 'GPL-2.0', url: 'https://github.com/YimMenu/YimMenuV2', patterns: [] };
const re = /Pattern<"([^"]+)">\("([^"]+)"\)/g;
const seen = new Set();
let m;
while ((m = re.exec(src)) !== null) {
  const [, sig, name] = m;
  if (seen.has(name)) continue;
  seen.add(name);
  out.patterns.push({ name, sig });
}
fs.writeFileSync(process.argv[3], JSON.stringify(out, null, 2));
console.log(`extracted ${out.patterns.length} unique patterns -> ${process.argv[3]}`);

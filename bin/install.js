#!/usr/bin/env node
// Installs the skill folder into ~/.claude/skills (default) or ./.claude/skills (--project).
// Usage: npx r36s-game-optimization-skill [--project] [--force] [--uninstall] [--dir <skills dir>]
const fs = require('fs');
const os = require('os');
const path = require('path');

const NAME = 'r36s-game-optimization';
const args = process.argv.slice(2);
const has = (f) => args.includes(f);
const dirIdx = args.indexOf('--dir');
const base = dirIdx >= 0 ? path.resolve(args[dirIdx + 1] || '')
  : has('--project') ? path.join(process.cwd(), '.claude', 'skills')
  : path.join(os.homedir(), '.claude', 'skills');
const src = path.join(__dirname, '..', NAME);
const dest = path.join(base, NAME);

if (has('--help') || has('-h')) {
  console.log('Usage: r36s-game-optimization-skill [--project] [--force] [--uninstall] [--dir <skills dir>]');
  process.exit(0);
}
if (has('--uninstall')) {
  fs.rmSync(dest, { recursive: true, force: true });
  console.log('Removed ' + dest);
  process.exit(0);
}
if (fs.existsSync(dest) && !has('--force')) {
  console.error(dest + ' already exists. Re-run with --force to overwrite.');
  process.exit(1);
}
fs.rmSync(dest, { recursive: true, force: true });
fs.mkdirSync(base, { recursive: true });
fs.cpSync(src, dest, { recursive: true });
console.log('Installed ' + NAME + ' to ' + dest + '\nStart a new Claude Code session to load it.');

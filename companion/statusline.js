#!/usr/bin/env node
// Status line de Claude Code: modelo | contexto | carpeta (rama) | esfuerzo + límites de uso 5h / semanal
const fs = require('fs');
const path = require('path');
const os = require('os');
const { execSync } = require('child_process');

const C = {
  reset: '\x1b[0m', dim: '\x1b[2m', cyan: '\x1b[36m', green: '\x1b[32m',
  yellow: '\x1b[33m', red: '\x1b[31m', gray: '\x1b[90m',
};

let raw = '';
process.stdin.on('data', (d) => (raw += d));
process.stdin.on('end', () => {
  let j = {};
  try { j = JSON.parse(raw); } catch {}
  // Volcado para depuración de los campos disponibles
  try { fs.writeFileSync(path.join(os.homedir(), '.claude', 'statusline-input.json'), raw); } catch {}

  const pick = (...vals) => vals.find((v) => v !== undefined && v !== null);
  const sep = `${C.gray} | ${C.reset}`;

  // Modelo
  const model = pick(j.model?.display_name, j.model?.id, 'Claude');

  // Contexto usado
  const cw = j.context_window || {};
  let ctx = pick(cw.used_percentage, cw.usedPercentage);
  if (ctx === undefined && cw.current_usage && cw.context_window_size) {
    const u = cw.current_usage;
    const used = (u.input_tokens || 0) + (u.cache_creation_input_tokens || 0) + (u.cache_read_input_tokens || 0);
    ctx = (used / cw.context_window_size) * 100;
  }
  ctx = Math.round(ctx || 0);

  // Carpeta y rama git
  const dir = pick(j.workspace?.current_dir, j.cwd, process.cwd());
  const git = (cmd) => execSync(cmd, { cwd: dir, stdio: ['ignore', 'pipe', 'ignore'] }).toString().trim();
  let branch = '';
  let dirty = 0;
  try {
    branch = git('git branch --show-current') || git('git rev-parse --short HEAD');
    dirty = git('git status --porcelain').split('\n').filter(Boolean).length;
  } catch {}
  const folder = path.basename(dir) +
    (branch ? ` (${branch}${dirty ? ` ${C.yellow}✱${dirty}${C.green}` : ''})` : '');

  // Esfuerzo
  let effort = pick(j.effort?.level, typeof j.effort === 'string' ? j.effort : undefined,
    j.model?.effort, process.env.CLAUDE_CODE_EFFORT_LEVEL);
  if (!effort) {
    try {
      effort = JSON.parse(fs.readFileSync(path.join(os.homedir(), '.claude', 'settings.json'), 'utf8')).effortLevel;
    } catch {}
  }

  const colorFor = (p) => (p >= 80 ? C.red : p >= 50 ? C.yellow : C.green);

  let line1 = `${C.cyan}${model}${C.reset}${sep}✍️ ${colorFor(ctx)}${ctx}%${C.reset}${sep}⚡ ${C.green}${folder}${C.reset}`;
  if (effort) line1 += `${sep}${C.gray}◑ ${effort}${C.reset}`;

  // Líneas cambiadas en la sesión
  const added = j.cost?.total_lines_added || 0;
  const removed = j.cost?.total_lines_removed || 0;
  if (added || removed) line1 += `${sep}${C.green}+${added}${C.reset} ${C.red}−${removed}${C.reset}`;

  // Aviso de caché fría (el siguiente mensaje reprocesa todo el contexto)
  const pc = j.prompt_cache;
  if (pc?.caching_observed && (pc.warm === false || (pc.expires_at && pc.expires_at * 1000 < Date.now()))) {
    line1 += `${sep}${C.cyan}❄ caché fría${C.reset}`;
  }
  const lines = [line1];

  // Límites de uso (5 horas y semanal)
  const fmtReset = (t, withDate) => {
    if (!t) return '';
    const d = new Date(typeof t === 'number' ? (t < 1e12 ? t * 1000 : t) : t);
    if (isNaN(d)) return '';
    const time = d.toLocaleTimeString('es-ES', { hour: '2-digit', minute: '2-digit' });
    return withDate ? `${d.toLocaleDateString('es-ES', { day: 'numeric', month: 'short' })}, ${time}` : time;
  };
  const bar = (p) => {
    const filled = Math.round(Math.min(100, Math.max(0, p)) / 10);
    return colorFor(p) + '●'.repeat(filled) + C.dim + '○'.repeat(10 - filled) + C.reset;
  };
  const rl = j.rate_limits || {};
  const rows = [
    ['actual ', pick(rl.five_hour, rl.fiveHour), false],
    ['semanal', pick(rl.seven_day, rl.sevenDay, rl.weekly), true],
  ];
  for (const [label, r, withDate] of rows) {
    if (!r) continue;
    const p = Math.round(pick(r.used_percentage, r.utilization, r.usedPercentage, 0));
    const reset = fmtReset(pick(r.resets_at, r.resetsAt), withDate);
    lines.push(`${C.gray}${label}${C.reset} ${bar(p)} ${colorFor(p)}${String(p).padStart(3)}%${C.reset}` +
      (reset ? ` ${C.gray}⟳ ${reset}${C.reset}` : ''));
  }

  process.stdout.write(lines.join('\n'));
});

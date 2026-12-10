// Makes the Revit add-in ribbon icons and the illustrations in the help (docs/user-guide).
//
//   cmake --build build --target rcd
//   RCD_BIN=build/rcd node tools/guide-images/make-images.mjs
//
// Icons: revit/RcDetailer.Revit/Resources/Icons/<name>.svg -> <name>-16.png, <name>-32.png.
// Illustrations: docs/user-guide/images/*.png, drawn from real engine runs of the models in
// models/ (the same small tests the guide asks for) and mock-ups of the add-in's dialogs, which
// copy the texts the commands build. Every illustration is labelled as one: nothing here is a
// Revit screenshot. Needs Node with Playwright (Chromium).

import { execFileSync } from 'node:child_process';
import { mkdirSync, readFileSync, readdirSync, mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { createRequire } from 'node:module';

const { chromium } = createRequire(import.meta.url)('playwright');  // CommonJS: also finds a global install

const here = dirname(fileURLToPath(import.meta.url));
const root = resolve(here, '..', '..');
const iconDir = join(root, 'revit', 'RcDetailer.Revit', 'Resources', 'Icons');
const outDir = join(root, 'docs', 'user-guide', 'images');
const rcd = resolve(process.env.RCD_BIN ?? join(root, 'build', 'rcd'));
const MOCKUP = 'Illustration: mock-up of the add-in. Not a Revit screenshot.';
const DIALOG_FROM_ENGINE = 'Illustration: mock-up of the add-in dialog, text from a real engine run. Not a Revit screenshot.';
const FROM_ENGINE = 'Illustration drawn from a real RC Detailer engine run. Not a Revit screenshot.';

// Ribbon buttons in App.cs order: icon file, label (\n = line break as on the ribbon), panel.
const SUPPORT = [['report', 'Report\nissue'], ['logs', 'Open\nlogs'], ['help', 'Help']];
const BUTTONS = [
  ['detail', 'Detail\nrebar'], ['sheets', 'Make\nsheets'], ['parts', 'Make\nparts'], ['pours', 'Pours'],
  ['load-pours', 'Load\npours'], ['junction', 'Set\njunction'], ['reset', 'Reset\nbars'],
  ['approve', 'Approve\nclashes'], ['standard', 'Standard'], ['export', 'Export\nmodel'],
  ...SUPPORT,
];

// Revit names pours after the element's UniqueId; members after the element's Mark.
const UID = { F1: 'e3a91c42-…-00034f1a', C1: 'e3a91c42-…-00034f6b', C2: 'e3a91c42-…-00034f9d', B1: 'e3a91c42-…-00035012' };
const uid = (id) => UID[id] ?? id;

const esc = (s) => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
const svgData = (svg) => `data:image/svg+xml;base64,${Buffer.from(svg).toString('base64')}`;
const icon = (name) => readFileSync(join(iconDir, `${name}.svg`), 'utf8');

function runEngine(model) {
  const out = mkdtempSync(join(tmpdir(), 'rcd-guide-'));
  execFileSync(rcd, ['--model', join(here, 'models', model), '--out', out], { stdio: 'ignore' });
  return { dir: out, result: JSON.parse(readFileSync(join(out, 'result.json'), 'utf8')) };
}

// The model with the engine's proposed pour recipe (Pours > Propose), and its run.
function runProposed(model) {
  const out = mkdtempSync(join(tmpdir(), 'rcd-guide-'));
  const proposed = join(out, 'proposed.json');
  execFileSync(rcd, ['--model', join(here, 'models', model), '--propose-pours', proposed], { stdio: 'ignore' });
  execFileSync(rcd, ['--model', proposed, '--out', out], { stdio: 'ignore' });
  return { model: JSON.parse(readFileSync(proposed, 'utf8')), result: JSON.parse(readFileSync(join(out, 'result.json'), 'utf8')) };
}

// ---------------------------------------------------------------- page chrome

const FONT = `'Segoe UI', 'DejaVu Sans', Arial, sans-serif`;
const page = (body, width, tag = MOCKUP) => `<!DOCTYPE html><html><head><meta charset="utf-8"><style>
  * { box-sizing: border-box; }
  body { margin: 0; padding: 16px; background: #f3f4f6; font: 13px ${FONT}; color: #1f2933; width: ${width + 32}px; }
  .tag { margin-top: 10px; font-size: 11px; color: #6b7280; font-style: italic; }
  .win { background: #fff; border: 1px solid #8b95a1; box-shadow: 0 4px 14px rgba(0,0,0,.18); }
  .title { background: #fff; border-bottom: 1px solid #e5e7eb; padding: 7px 10px; font-size: 12px; display: flex; justify-content: space-between; }
  .title b { font-weight: 400; } .x { color: #4b5563; }
  .body { padding: 14px 18px; } .main { font-size: 15px; color: #1d4e89; margin-bottom: 8px; }
  .foot { background: #f0f0f0; border-top: 1px solid #dfe3e8; padding: 10px 14px; display: flex; justify-content: flex-end; gap: 8px; }
  .btn { border: 1px solid #adb5bd; background: #fdfdfd; padding: 4px 18px; font-size: 12px; border-radius: 2px; }
  .btn.def { border-color: #2e86de; }
  pre { margin: 0; font: 12px ${FONT}; white-space: pre-wrap; line-height: 1.45; }
  .link { display: flex; gap: 10px; align-items: center; padding: 8px 6px; color: #1d4e89; font-size: 14px; }
  .link:before { content: '➔'; color: #2e8b57; }
  .list { border: 1px solid #adb5bd; height: 150px; padding: 2px 4px; font-size: 12px; overflow: hidden; }
  .list div { padding: 1px 2px; } .sel { background: #cce4f7; }
</style></head><body>${body}<div class="tag">${tag}</div></body></html>`;

const dialog = (title, inner, buttons = ['Close']) => `<div class="win">
  <div class="title"><b>${esc(title)}</b><span class="x">✕</span></div>
  <div class="body">${inner}</div>
  <div class="foot">${buttons.map((b, i) => `<span class="btn${i === 0 ? ' def' : ''}">${esc(b)}</span>`).join('')}</div></div>`;

const taskDialog = (text, opts = {}) => dialog('RC Detailer',
  `${opts.main ? `<div class="main">${esc(opts.main)}</div>` : ''}<pre>${esc(text)}</pre>${opts.extra ?? ''}`,
  opts.buttons ?? ['Close']);

// ---------------------------------------------------------------- ribbon

function ribbon() {
  const tabs = ['File', 'Architecture', 'Structure', 'Insert', 'Annotate', 'View', 'Manage', 'Add-Ins', 'RC Detailer'];
  const support = new Set(SUPPORT.map(([name]) => name));
  const button = ([name, label]) => `<div class="rb" ${name === 'detail' ? 'style="background:#dbeafe;outline:1px solid #93c5fd"' : ''}>
      <img src="${svgData(icon(name))}" width="32" height="32"><span>${esc(label).replace('\n', '<br>')}</span></div>`;
  const panel = (title, list) => `<div class="panel"><div class="row">${list.map(button).join('')}</div><div class="pname">${title}</div></div>`;
  return page(`<style>
    .ribbon { background: #fff; border: 1px solid #b8c0ca; }
    .tabs { display: flex; background: #2b3440; padding: 0 6px; }
    .tabs span { color: #e5e7eb; padding: 6px 10px; font-size: 12px; }
    .tabs span.on { background: #fff; color: #1f2933; font-weight: 600; }
    .panel { display: inline-flex; flex-direction: column; border-right: 1px solid #d1d5db; margin: 6px 0 0 6px; }
    .row { display: flex; gap: 2px; padding: 0 4px; }
    .rb { display: flex; flex-direction: column; align-items: center; width: 62px; padding: 4px 2px; font-size: 11px; text-align: center; line-height: 1.15; }
    .rb img { margin-bottom: 4px; }
    .pname { text-align: center; font-size: 11px; color: #4b5563; background: #eef0f3; padding: 3px; margin-top: 4px; }
  </style>
  <div class="ribbon">
    <div class="tabs">${tabs.map((t) => `<span class="${t === 'RC Detailer' ? 'on' : ''}">${t}</span>`).join('')}</div>
    ${panel('Detailing', BUTTONS.filter(([name]) => !support.has(name)))}${panel('Support', SUPPORT)}
  </div>`, 840);
}

function iconSheet() {
  const cells = BUTTONS.map(([name, label]) => `<div class="c"><img src="${svgData(icon(name))}" width="64" height="64">
    <img src="${svgData(icon(name))}" width="16" height="16"><span>${esc(label.replace('\n', ' '))}</span></div>`).join('');
  return page(`<style>.g{display:grid;grid-template-columns:repeat(5,1fr);gap:10px;background:#fff;border:1px solid #d1d5db;padding:14px}
    .c{display:flex;flex-direction:column;align-items:center;gap:6px;font-size:12px}</style><div class="g">${cells}</div>`, 640);
}

// ---------------------------------------------------------------- 3D view of an engine result

const COS30 = Math.cos(Math.PI / 6), SIN30 = 0.5;
const proj = ([x, y, z]) => [(x - y) * COS30, (x + y) * SIN30 - z];

function boxFaces({ min: a, max: b }) {
  const P = (x, y, z) => proj([x, y, z]);
  return [  // the three faces seen from +x, +y, above
    [P(a[0], a[1], b[2]), P(b[0], a[1], b[2]), P(b[0], b[1], b[2]), P(a[0], b[1], b[2])],
    [P(b[0], a[1], a[2]), P(b[0], b[1], a[2]), P(b[0], b[1], b[2]), P(b[0], a[1], b[2])],
    [P(a[0], b[1], a[2]), P(b[0], b[1], a[2]), P(b[0], b[1], b[2]), P(a[0], b[1], b[2])],
  ];
}

const BAR_COLOURS = ['#a93226', '#1f618d', '#b9770e', '#117a65', '#6c3483', '#2e4053', '#d35400', '#2e86c1', '#7d6608', '#c2185b'];

/** Isometric SVG of concrete, obstructions and bars. mode 'bars': coloured by mark with a legend;
 *  'clash': every bar grey, bars in findings red (new) / orange (still open), as the RCD Clashes view. */
function view3d(result, model, { mode = 'bars', width = 760, height = 560, title = '' } = {}) {
  const clashBars = new Map();
  for (const i of result.issues) if (i.severity !== 'INFO' && i.bars) for (const b of i.bars) clashBars.set(b, i.status);
  const boxes = model.elements.map((e) => e.box);
  const obstructions = (model.obstructions ?? []).map((o) => o.box);
  const pts = [...boxes, ...obstructions].flatMap(({ min, max }) => [min, max, [min[0], max[1], min[2]], [max[0], min[1], max[2]],
    [min[0], max[1], max[2]], [max[0], min[1], min[2]], [min[0], min[1], max[2]], [max[0], max[1], min[2]]].map(proj));
  for (const b of result.bars) for (const p of b.path) pts.push(proj(p));
  const xs = pts.map((p) => p[0]), ys = pts.map((p) => p[1]);
  const [x0, x1, y0, y1] = [Math.min(...xs), Math.max(...xs), Math.min(...ys), Math.max(...ys)];
  const legendW = mode === 'bars' ? 290 : 0, pad = 30;
  const s = Math.min((width - legendW - 2 * pad) / (x1 - x0), (height - 2 * pad - 20) / (y1 - y0));
  width = Math.max(Math.ceil((x1 - x0) * s + legendW + 2 * pad), mode === 'clash' ? 520 : 0);  // crop unused space
  const T = ([u, v]) => `${(pad + (u - x0) * s).toFixed(1)},${(pad + 20 + (v - y0) * s).toFixed(1)}`;
  const poly = (face, attrs) => `<polygon points="${face.map(T).join(' ')}" ${attrs}/>`;

  const marks = [...new Set(result.bars.map((b) => b.mark))];
  const colour = (b) => mode === 'clash'
    ? (clashBars.has(b.id) ? (clashBars.get(b.id) === 'new' ? '#e00000' : '#f39c12') : '#b8bec6')
    : BAR_COLOURS[marks.indexOf(b.mark) % BAR_COLOURS.length];
  const ordered = [...result.bars].sort((a, b) => clashBars.has(a.id) - clashBars.has(b.id));
  const bars = ordered.map((b) => `<polyline points="${b.path.map((p) => T(proj(p))).join(' ')}" fill="none"
      stroke="${colour(b)}" stroke-width="${Math.max(1.4, b.dia * s * (mode === 'clash' && clashBars.has(b.id) ? 2.2 : 1)).toFixed(2)}"
      stroke-linejoin="round" stroke-linecap="round"/>`).join('');
  const concrete = boxes.flatMap(boxFaces).map((f) => poly(f, 'fill="#9aa3af" fill-opacity="0.16" stroke="#6b7280" stroke-width="0.8"')).join('');
  const obst = obstructions.flatMap(boxFaces).map((f) => poly(f, 'fill="#2e86de" fill-opacity="0.22" stroke="#1f618d" stroke-width="1"')).join('');

  let legend = '';
  if (mode === 'bars') {
    const rows = marks.map((m, i) => {
      const bs = result.bars.filter((b) => b.mark === m);
      const b = bs[0];
      return `<g transform="translate(${width - legendW + 10},${60 + i * 22})"><rect width="16" height="6" y="-6" fill="${BAR_COLOURS[i % BAR_COLOURS.length]}"/>
        <text x="24" font-size="12">${esc(m)}  ${bs.length} × H${b.dia} ${esc(b.role)} (shape ${esc(b.shape.code)})</text></g>`;
    }).join('');
    legend = `<text x="${width - legendW + 10}" y="36" font-size="12" font-weight="600">Rebar Mark · bars · role</text>${rows}`;
  } else {
    legend = `<g font-size="12"><rect x="${pad}" y="${height - 26}" width="16" height="6" fill="#e00000"/><text x="${pad + 22}" y="${height - 20}">new finding</text>
      <rect x="${pad + 120}" y="${height - 26}" width="16" height="6" fill="#f39c12"/><text x="${pad + 142}" y="${height - 20}">still open</text>
      <rect x="${pad + 230}" y="${height - 28}" width="16" height="10" fill="#2e86de" fill-opacity="0.3" stroke="#1f618d"/><text x="${pad + 252}" y="${height - 20}">linked-model obstruction</text></g>`;
  }
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="${width}" height="${height}" font-family="${FONT}" fill="#1f2933">
    <rect width="100%" height="100%" fill="#fff"/><text x="${pad}" y="24" font-size="14" font-weight="600">${esc(title)}</text>
    ${concrete}${obst}${bars}${legend}</svg>`;
  return page(svg, width, FROM_ENGINE);
}

// ---------------------------------------------------------------- dialog texts (as the commands build them)

function detailSummary(result, warnings, { kept = false } = {}) {
  const n = result.bars.length;
  const lines = [kept ? `Rebar: 0 new, 0 changed, ${n} unchanged (kept), 0 removed; 0 hosted on parts`
                      : `Rebar: ${n} new, 0 changed, 0 unchanged (kept), 0 removed; 0 hosted on parts`];
  for (const p of result.pours)
    lines.push(`  ${p.sequence}. ${uid(p.name)}: ${result.bars.filter((b) => b.hostPour === p.id).length} bars, ` +
               `${result.castIns.filter((c) => c.pour === p.id).length} cast-ins`);
  const systems = describeSystems(result.systems ?? []);
  if (systems.length) lines.push('Construction systems:', ...systems.map((l) => `  ${l}`));
  for (const i of result.issues.filter((i) => i.severity !== 'INFO')) lines.push(`[${i.severity}] ${i.member}: ${i.message}`);
  for (const w of warnings) lines.push(`[WARNING] ${w}`);
  const count = (s) => result.issues.filter((i) => i.status === s).length;
  const flagged = new Set(result.issues.filter((i) => i.severity !== 'INFO').flatMap((i) => i.bars ?? [])).size;
  let text = lines.join('\n') + '\n';
  if (flagged) text += `${flagged} rebar in clash/cover findings: selected, and shown in the 'RCD Clashes' 3D view (red new, orange still open).\n`;
  text += `Findings: ${kept ? 0 : count('new')} new, ${kept ? count('new') : count('active')} still open, ${count('resolved')} resolved since the last run.`;
  return text;
}

// As Systems.Describe in the add-in: one line per system, roles and how they were recognised.
function describeSystems(matches) {
  const groupCounts = (items, key) => {
    const counts = new Map();
    for (const m of items) counts.set(key(m), (counts.get(key(m)) ?? 0) + 1);
    return [...counts];
  };
  return [...new Set(matches.map((m) => m.system))].map((system) => {
    const of = matches.filter((m) => m.system === system);
    const roles = groupCounts(of, (m) => m.role).map(([r, n]) => `${n} ${r}`).join(', ');
    const by = groupCounts(of, (m) => m.recognisedBy).map(([b, n]) => `${b.toLowerCase()} ${n}`).join(', ');
    const instances = new Set(of.filter((m) => m.instance).map((m) => m.instance)).size;
    return `${system}${instances ? ` x${instances}` : ''}: ${roles} (by ${by})`;
  });
}

const NO_RECIPE = 'No pour recipe stored: every element is its own pour. Use Pours > Propose (or Load pours) to set one.';

// As PourRecipe.Describe in the add-in.
function describeStep(o) {
  switch (o.op) {
    case 'split': return `split ${uid(o.pour)} at ${o.plane.axis} ${Math.round(o.plane.value)} -> ${o.low} | ${o.high}`;
    case 'combine': return `combine ${o.pours.map(uid).join(' + ')} -> ${o.id}`;
    case 'sequence': return `sequence ${o.pour} = ${o.value}`;
    case 'rename': return `rename ${o.pour} to ${o.name}`;
    default: return o.op;
  }
}

function pourEditor(result, model, { selected = 2 } = {}) {
  const steps = model.pourRecipe.map((o) => `<div>${esc(describeStep(o))}</div>`).join('');
  const pours = result.pours.map((p, i) => `<div class="${i === selected ? 'sel' : ''}">${p.sequence}. ${esc(uid(p.name))}  [${p.kind}, ${p.sourceElements.length} element(s)]</div>`).join('');
  const btns = ['Propose', 'Combine picked...', 'Combine selected...', 'Split...', 'Sequence...', 'Rename...', 'Remove step', 'Step up', 'Step down', 'Save', 'Cancel']
    .map((b) => `<span class="btn">${b}</span>`).join(' ');
  return page(`<div class="win"><div class="title"><b>RC Detailer: pours</b><span class="x">✕</span></div>
    <div class="body" style="display:grid;grid-template-columns:1fr 1fr;gap:8px">
      <div><div>Recipe steps (replayed in order)</div><div class="list">${steps}</div></div>
      <div><div>Pours (casting order)</div><div class="list">${pours}</div></div></div>
    <div class="foot" style="justify-content:flex-start;flex-wrap:wrap">${btns}</div></div>`, 820);
}

function standardForm() {
  const box = (state, label) => `<div style="display:flex;gap:8px;align-items:center;margin:4px 0">
    <span style="width:14px;height:14px;border:1px solid #4b5563;display:inline-flex;align-items:center;justify-content:center;font-size:11px">
    ${state === 'on' ? '✓' : state === 'mid' ? '<span style="width:8px;height:8px;background:#2e86de"></span>' : ''}</span>${esc(label)}</div>`;
  const num = (label, v) => `<div style="display:flex;justify-content:space-between;gap:14px;margin:5px 0"><span>${esc(label)}</span>
    <span style="width:80px;border:1px solid #adb5bd;padding:1px 4px">${v}</span></div>`;
  return page(dialog('RC Detailer: standard', [
    box('mid', 'Diagonal bars at opening corners'), box('on', 'U-bars round wall openings'),
    box('mid', 'U-bars at wall L corners (instead of L-bars)'), box('mid', 'Fix common clashes automatically'),
    box('off', 'Crank straight bars locally (instead of moving the whole bar)'),
    box('mid', 'Lift pits: U-bars at the wall corners'),
    num('Largest automatic link nudge (mm)', ''), num('Largest move clear of a cast-in (mm)', '75'),
    num('Crank slope, run per unit offset (1 in n)', ''),
    num('Proposed pours: kicker height (mm, 0 = none)', ''), num('Proposed pours: longest wall lift (mm)', '3000'),
    num('Lift pits: largest plan size recognised (mm)', ''), num('Lift pits: tallest walls recognised (mm)', ''),
    '<div style="color:#6b7280;margin-top:6px">Middle state / blank = engine default.</div>'].join(''), ['OK', 'Cancel']), 520);
}

// ---------------------------------------------------------------- main

async function main() {
  mkdirSync(outDir, { recursive: true });
  const browser = await chromium.launch();
  const shot = async (html, file, scale = 2) => {
    const p = await browser.newPage({ deviceScaleFactor: scale, viewport: { width: 1200, height: 800 } });
    await p.setContent(html);
    await (await p.$('body')).screenshot({ path: join(outDir, file) });
    await p.close();
  };

  // Ribbon icons for the add-in: 32 px (large button) and 16 px (small / quick access).
  for (const name of readdirSync(iconDir).filter((f) => f.endsWith('.svg')).map((f) => f.slice(0, -4))) {
    for (const size of [16, 32]) {
      const p = await browser.newPage({ viewport: { width: size, height: size } });
      await p.setContent(`<body style="margin:0"><img src="${svgData(icon(name))}" width="${size}" height="${size}"></body>`);
      await p.screenshot({ path: join(iconDir, `${name}-${size}.png`), omitBackground: true, clip: { x: 0, y: 0, width: size, height: size } });
      await p.close();
    }
  }

  await shot(ribbon(), 'ribbon.png');
  await shot(iconSheet(), 'icons.png');

  const model = (f) => JSON.parse(readFileSync(join(here, 'models', f), 'utf8'));
  const column = runEngine('column.json');
  const beam = runEngine('beam.json');
  const clash = runEngine('clash.json');
  const split = runEngine('column-split.json');

  await shot(view3d(column.result, model('column.json'), { title: 'Detail rebar: 400×400 column on a pad (3D view, concrete transparent)' }), 'detail-column-3d.png');
  await shot(view3d(beam.result, model('beam.json'), { width: 900, height: 470, title: 'Detail rebar: beam between two columns' }), 'detail-beam-3d.png');
  await shot(view3d(clash.result, model('clash.json'), { mode: 'clash', width: 900, height: 470, title: "3D view 'RCD Clashes': a linked duct through the beam" }), 'rcd-clashes-3d.png');

  const colWarn = [NO_RECIPE, 'Column C1: no RCD design parameters, using defaults (4H20, H8 links)'];
  await shot(page(taskDialog(detailSummary(column.result, colWarn)), 620, DIALOG_FROM_ENGINE), 'detail-summary.png');
  await shot(page(taskDialog(detailSummary(column.result, colWarn, { kept: true })), 620, DIALOG_FROM_ENGINE), 'detail-summary-rerun.png');
  const clashWarn = [NO_RECIPE, 'Column C1: no RCD design parameters, using defaults (4H20, H8 links)',
    'Column C2: no RCD design parameters, using defaults (4H20, H8 links)', 'Beam B1: no RCD design parameters, using defaults (3H20 B, 2H16 T, H8@200)'];
  await shot(page(taskDialog(detailSummary(clash.result, clashWarn)), 760, DIALOG_FROM_ENGINE), 'detail-summary-clash.png');

  const sheetCount = clash.result.drawings.sheets.length;
  const viewCount = clash.result.drawings.sheets.reduce((n, s) => n + s.views.length, 0);
  await shot(page(taskDialog(`Sheets: ${sheetCount} (${sheetCount} new), views created: ${viewCount}\n${NO_RECIPE}`), 560, DIALOG_FROM_ENGINE), 'make-sheets-dialog.png');
  const sheetSvg = readFileSync(join(clash.dir, 'sheets', 'BEAMS.svg'), 'utf8');
  await shot(page(`<div class="win" style="padding:8px">${sheetSvg}</div>`, 1300, FROM_ENGINE), 'make-sheets-beams.png', 1);

  await shot(page(taskDialog(`Divided into parts per pour: 0; up to date: 0; parts removed: 0\n${NO_RECIPE}`), 560), 'make-parts-dialog.png');
  await shot(pourEditor(split.result, model('column-split.json')), 'pours-editor.png');
  const proposed = runProposed('column.json');
  await shot(pourEditor(proposed.result, proposed.model, { selected: -1 }), 'pours-propose.png');
  await shot(page(taskDialog('Stored 2 pour operations.'), 420), 'load-pours-dialog.png');
  await shot(page(taskDialog('', {
    main: 'B1 primary at its junction with B2?', buttons: ['Cancel'],
    extra: '<div class="link">Make B1 primary</div><div class="link">Clear: use the automatic rule</div>',
  }), 480), 'junction-dialog.png');
  await shot(page(taskDialog('No RC Detailer rebar selected. Reset all 3 kept bar edits?', { buttons: ['Yes', 'No'] }), 480), 'reset-dialog.png');
  const finding = clash.result.issues.find((i) => i.severity !== 'INFO');
  await shot(page(taskDialog(`${finding.member}: ${finding.message}`, { main: 'Approve 1 finding(s)?', buttons: ['OK', 'Cancel'] }), 620, DIALOG_FROM_ENGINE), 'approve-dialog.png');
  await shot(standardForm(), 'standard-form.png');

  // Construction systems: a pile cap on a pile with a ground beam, and a lift pit (proposed pours).
  const piled = runProposed('piled.json');
  await shot(view3d(piled.result, piled.model, { width: 900, height: 470, title: 'Construction systems: pile cap, pile and ground beam; lift pit' }), 'systems-3d.png');
  await shot(page(taskDialog(detailSummary(piled.result, [])), 680, DIALOG_FROM_ENGINE), 'systems-summary.png');
  await shot(page(taskDialog(`Wrote C:\\Users\\you\\Documents\\rcd-model.json\n${NO_RECIPE}`), 560), 'export-dialog.png');

  await browser.close();
}

await main();

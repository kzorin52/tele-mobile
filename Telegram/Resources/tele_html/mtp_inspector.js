(function () {
'use strict';

const kSchema = 'https://schema.jppgr.am/constructor/';
const kStringLimit = 300;
const kExpandDepth = 3;
const kVectorOpenLimit = 40;
const kKinds = [['s', 'send'], ['r', 'recv'], ['o', 'other']];
const kWrappers = new Set(['core_message', 'msg_container', 'rpc_result', 'initConnection']);

const state = {
	info: null,
	entries: [],
	byId: new Map(),
	sent: new Map(),
	answers: new Map(),
	offDcs: new Set(),
	kinds: { s: true, r: true, o: false },
	query: '',
	matches: null,
	view: [],
	selected: 0,
	detail: null,
	nonce: 0,
	queryTimer: 0,
	queryToken: 0,
	listToken: 0,
	last: -1,
	loading: false,
	pollTimer: 0,
	detailToken: 0,
	from: -1,
	till: -1,
	flashTimer: 0,
};
const els = {};

function post(message) {
	if (window.external && window.external.invoke) {
		window.external.invoke(JSON.stringify(message));
	}
}

function fetchJson(path) {
	return fetch(path, { cache: 'no-store' }).then(function (response) {
		if (!response.ok) {
			throw new Error(String(response.status));
		}
		return response.json();
	});
}

function hex(text) {
	const bytes = new TextEncoder().encode(text);
	let result = '';
	for (let i = 0; i < bytes.length; ++i) {
		result += bytes[i].toString(16).padStart(2, '0');
	}
	return result;
}

function el(tag, className, text) {
	const result = document.createElement(tag);
	if (className) {
		result.className = className;
	}
	if (text !== undefined) {
		result.textContent = text;
	}
	return result;
}

function span(className, text) {
	return el('span', className, text);
}

function link(className, text, callback, title) {
	const result = span(className, text);
	result.addEventListener('click', function (e) {
		e.preventDefault();
		e.stopPropagation();
		callback();
	});
	if (title) {
		result.title = title;
	}
	return result;
}

function rowHeight() {
	return parseInt(getComputedStyle(document.documentElement).getPropertyValue('--row'), 10) || 24;
}

function flash(text, duration) {
	els.flash.textContent = text;
	els.flash.classList.add('shown');
	clearTimeout(state.flashTimer);
	state.flashTimer = setTimeout(function () {
		els.flash.classList.remove('shown');
	}, duration || 1200);
}

function confirmShown() {
	return els.confirm.classList.contains('shown');
}

function hideConfirm() {
	els.confirm.classList.remove('shown');
}

function askClear() {
	fetchJson('clear/' + (++state.nonce) + '.json').then(function (info) {
		if (!info.files) {
			flash(info.text, 4000);
			return;
		}
		els.confirmText.textContent = info.text;
		els.confirmOk.textContent = info.confirm;
		els.confirmCancel.textContent = info.cancel;
		els.confirm.classList.add('shown');
		els.confirmOk.focus();
	}).catch(function () {
	});
}

function resetDetail() {
	state.selected = 0;
	state.detail = null;
	++state.detailToken;
	els.detail.textContent = '';
	els.detail.appendChild(els.placeholder);
}

function copy(text) {
	post({ event: 'copy', text: text });
	flash('Copied');
}

function openSchema(name) {
	post({ event: 'open', url: kSchema + name });
}

function kindName(kind) {
	return kind === 's' ? 'send' : kind === 'r' ? 'recv' : 'other';
}

function kindArrow(kind) {
	return kind === 's' ? '\u2192' : kind === 'r' ? '\u2190' : '\u00b7';
}

function formatSize(size) {
	if (!size) {
		return '';
	} else if (size < 1024) {
		return size + ' B';
	} else if (size < 1024 * 1024) {
		return (size / 1024).toFixed(1) + ' KB';
	}
	return (size / 1024 / 1024).toFixed(1) + ' MB';
}

function applyTheme() {
	const root = document.documentElement;
	const night = getComputedStyle(root).getPropertyValue('--td-night').trim() === '1';
	root.dataset.theme = night ? 'dark' : 'light';
}

function setLoading(loading) {
	state.loading = loading;
	clearTimeout(state.pollTimer);
	if (loading) {
		state.pollTimer = setTimeout(loadList, 700);
	}
}

function loadList() {
	const query = els.filter.value.trim();
	const token = ++state.listToken;
	return fetchJson('list/' + (++state.nonce) + '.' + hex(query) + '.json').then(function (info) {
		if (token !== state.listToken) {
			return;
		}
		state.info = info;
		state.last = info.last;
		setLoading(info.loading);
		state.entries = info.entries;
		state.byId = new Map();
		state.sent = new Map();
		state.answers = new Map();
		for (const entry of info.entries) {
			state.byId.set(entry.i, entry);
			if (entry.k === 's' && entry.m) {
				entry.m.forEach(function (id, index) {
					state.sent.set(id, { i: entry.i, n: entry.mn ? entry.mn[index] : entry.n, t: entry.t });
				});
			} else if (entry.k === 'r' && entry.r) {
				entry.r.forEach(function (id, index) {
					state.answers.set(id, { i: entry.i, n: entry.rn ? entry.rn[index] : entry.n, t: entry.t });
				});
			}
		}
		renderChips();
		const current = els.filter.value.trim();
		state.query = current;
		if (!current) {
			state.matches = null;
			applyView();
		} else if (info.matches && info.query === current) {
			++state.queryToken;
			state.matches = new Set(info.matches);
			applyView();
		} else {
			runQuery();
		}
	}).catch(function () {
		if (token === state.listToken) {
			els.status.textContent = 'Could not read the logs.';
		}
	});
}

function applyView() {
	const kinds = state.kinds;
	const off = state.offDcs;
	const matches = state.matches;
	state.view = state.entries.filter(function (entry) {
		return kinds[entry.k] && !off.has(entry.d) && (!matches || matches.has(entry.i));
	});
	els.spacer.style.height = (state.view.length * rowHeight()) + 'px';
	renderRows(true);
	renderStatus();
	renderEmpty();
}

function renderStatus() {
	const info = state.info;
	if (!info) {
		els.status.textContent = 'Reading the logs...';
		return;
	}
	let text = 'Showing ' + state.view.length + ' of ' + state.entries.length
		+ ' entries from ' + info.files + (info.files === 1 ? ' file' : ' files')
		+ ' \u00b7 keeps the newest ' + info.maxEntries + ' entries, up to '
		+ info.maxMb + ' MB of logs';
	if (info.trimmed) {
		text += ', older ones were dropped';
	}
	if (state.loading) {
		text += ' \u00b7 reading...';
	}
	els.status.textContent = text;
}

function renderEmpty() {
	const info = state.info;
	let text = '';
	if (info && !state.view.length && state.loading) {
		text = 'Reading the logs...';
	} else if (info && !state.entries.length) {
		text = 'No MTProto entries yet.\n\nTurn on debug logs in tele settings \u2192 debug, use the app for a bit and press refresh.';
	} else if (info && !state.view.length) {
		text = 'Nothing matches the filter.';
	}
	els.empty.textContent = text;
	els.empty.style.display = text ? 'block' : 'none';
}

function makeRow(entry) {
	const row = el('div', 'row' + (entry.i === state.selected ? ' selected' : ''));
	row.dataset.id = String(entry.i);
	row.appendChild(span('dim', entry.t));
	const dir = span('dir dir-' + entry.k, kindArrow(entry.k));
	dir.title = kindName(entry.k);
	row.appendChild(dir);
	row.appendChild(span('dim', entry.d));
	const name = span('', entry.n);
	name.title = entry.n;
	row.appendChild(name);
	row.appendChild(span('size', formatSize(entry.s)));
	return row;
}

function renderRows(force) {
	const height = rowHeight();
	const top = els.list.scrollTop;
	const from = Math.max(0, Math.floor(top / height) - 8);
	const till = Math.min(state.view.length, Math.ceil((top + els.list.clientHeight) / height) + 8);
	if (!force && from === state.from && till === state.till) {
		return;
	}
	state.from = from;
	state.till = till;
	els.rows.style.transform = 'translateY(' + (from * height) + 'px)';
	const fragment = document.createDocumentFragment();
	for (let i = from; i < till; ++i) {
		fragment.appendChild(makeRow(state.view[i]));
	}
	els.rows.textContent = '';
	els.rows.appendChild(fragment);
}

function ensureVisible(index) {
	const height = rowHeight();
	const top = index * height;
	if (top < els.list.scrollTop) {
		els.list.scrollTop = top;
	} else if (top + height > els.list.scrollTop + els.list.clientHeight) {
		els.list.scrollTop = top + height - els.list.clientHeight;
	}
}

function select(id, reveal) {
	state.selected = id;
	if (reveal) {
		const index = state.view.findIndex(function (entry) {
			return entry.i === id;
		});
		if (index >= 0) {
			ensureVisible(index);
		}
	}
	renderRows(true);
	const token = ++state.detailToken;
	fetchJson('entry/' + id + '.json').then(function (entry) {
		if (token === state.detailToken && entry) {
			els.detail.scrollTop = 0;
			renderDetail(entry);
		}
	}).catch(function () {
	});
}

function move(delta) {
	if (!state.view.length) {
		return;
	}
	const index = state.view.findIndex(function (entry) {
		return entry.i === state.selected;
	});
	const next = (index < 0)
		? 0
		: Math.max(0, Math.min(state.view.length - 1, index + delta));
	select(state.view[next].i, true);
}

function renderChips() {
	els.kinds.textContent = '';
	for (const [kind, label] of kKinds) {
		const chip = el('button', 'chip ui kind-' + kind + (state.kinds[kind] ? ' on' : ''), label);
		chip.type = 'button';
		chip.addEventListener('click', function () {
			state.kinds[kind] = !state.kinds[kind];
			renderChips();
			applyView();
		});
		els.kinds.appendChild(chip);
	}
	els.dcs.textContent = '';
	const dcs = state.info ? state.info.dcs : [];
	for (const dc of dcs) {
		const chip = el('button', 'chip' + (state.offDcs.has(dc) ? '' : ' on'), dc);
		chip.type = 'button';
		chip.title = 'Double click to show only this dc';
		chip.addEventListener('click', function () {
			if (state.offDcs.has(dc)) {
				state.offDcs.delete(dc);
			} else {
				state.offDcs.add(dc);
			}
			renderChips();
			applyView();
		});
		chip.addEventListener('dblclick', function () {
			state.offDcs = new Set(dcs.filter(function (other) {
				return other !== dc;
			}));
			renderChips();
			applyView();
		});
		els.dcs.appendChild(chip);
	}
}

function runQuery() {
	const query = els.filter.value.trim();
	state.query = query;
	if (!query) {
		state.matches = null;
		applyView();
		return;
	}
	const token = ++state.queryToken;
	fetchJson('find/' + hex(query) + '.' + (++state.nonce) + '.json').then(function (found) {
		if (token !== state.queryToken) {
			return;
		} else if (found.last !== state.last) {
			loadList();
			return;
		}
		setLoading(found.loading);
		state.matches = new Set(found.ids);
		applyView();
	}).catch(function () {
		if (token === state.queryToken) {
			loadList();
		}
	});
}

function textOf(node, level) {
	const prefix = node.p ? node.p + ' ' : '';
	const spaces = function (count) {
		return '  '.repeat(count);
	};
	if ('err' in node) {
		return prefix + '[ERROR] (' + node.err + ')';
	} else if ('o' in node) {
		if (!node.f.length) {
			return prefix + '{ ' + node.o + ' }';
		}
		let result = prefix + '{ ' + node.o + '\n' + spaces(level);
		node.f.forEach(function (field, index) {
			if (index) {
				result += ',\n' + spaces(level);
			}
			result += '  ' + field[0] + ': ' + textOf(field[1], level + 1);
		});
		return result + ',\n' + spaces(level) + '}';
	} else if ('v' in node) {
		let result = prefix + '[ vector<' + (node.e || '0x0') + '> (' + node.n + ')';
		if (!node.v.length) {
			return result + ' ]';
		}
		result += '\n' + spaces(level);
		for (const item of node.v) {
			result += '  ' + textOf(item, level + 1) + ',\n' + spaces(level);
		}
		return result + ']';
	} else if ('g' in node) {
		return prefix + 'YES [ BY BIT ' + node.b + ' IN FIELD ' + node.g + ' ]';
	} else if (node.t === 'STRING') {
		return prefix + '"' + node.s.replace(/\\/g, '\\\\').replace(/"/g, '\\"').replace(/\n/g, '\\n') + '" [STRING]';
	} else if (node.t === 'BYTES') {
		return prefix + node.s + (node.x ? '...' : '') + ' [' + node.n + ' BYTES]';
	}
	return prefix + node.s + ' [' + node.t + ']';
}

function jsonOf(node) {
	if ('err' in node) {
		return { _error: node.err };
	} else if ('o' in node) {
		const result = { _: node.o };
		for (const field of node.f) {
			result[field[0]] = jsonOf(field[1]);
		}
		return result;
	} else if ('v' in node) {
		return node.v.map(jsonOf);
	} else if ('g' in node) {
		return true;
	} else if (node.t === 'INT' || node.t === 'DOUBLE') {
		const number = Number(node.s);
		return isFinite(number) ? number : node.s;
	}
	return node.s;
}

function isWrapper(node) {
	return ('o' in node) && (kWrappers.has(node.o) || node.o.indexOf('invoke') === 0);
}

function openOnSchema(path, primary) {
	if (state.detail) {
		post({ event: 'schema', id: state.detail.i, path: path, primary: primary });
	}
}

function addActions(line, node, scalar, path) {
	const actions = span('json-actions ui');
	if (scalar) {
		actions.appendChild(link('link', 'copy', function () {
			copy(('s' in node) ? node.s : textOf(node, 0));
		}));
	} else {
		actions.appendChild(link('link', 'copy', function () {
			copy(textOf(node, 0));
		}, 'Copy as log text'));
		actions.appendChild(link('link', 'json', function () {
			copy(JSON.stringify(jsonOf(node), null, 2));
		}, 'Copy as JSON'));
		if (node.z) {
			actions.appendChild(link('link', 'schema', function () {
				openOnSchema(path, false);
			}, 'Open this object on schema.jppgr.am'));
		}
	}
	line.appendChild(actions);
}

function ctorName(node) {
	const quoted = '"' + node.o + '"';
	if (node.l) {
		return link('json-ctor-link', quoted, function () {
			openSchema(node.o);
		}, 'Open ' + node.o + ' on schema.jppgr.am');
	}
	return span('json-string', quoted);
}

function jumpTargets(value) {
	const result = [];
	const current = state.detail ? state.detail.i : 0;
	const kind = state.detail ? state.detail.k : '';
	const request = (kind === 'r') ? state.sent.get(value) : null;
	if (request && request.i !== current) {
		result.push(['request', request.i]);
	}
	const response = (kind === 's') ? state.answers.get(value) : null;
	if (response && response.i !== current) {
		result.push(['response', response.i]);
	}
	return result;
}

function appendString(line, value) {
	const long = value.length > kStringLimit;
	const text = span('json-string', long
		? JSON.stringify(value.slice(0, kStringLimit)).slice(0, -1) + '\u2026"'
		: JSON.stringify(value));
	line.appendChild(text);
	if (long) {
		const more = link('json-more ui', 'show all ' + value.length + ' chars', function () {
			text.textContent = JSON.stringify(value);
			more.remove();
		});
		line.appendChild(more);
	}
}

function appendScalar(line, node) {
	if ('err' in node) {
		line.appendChild(span('json-error', 'decode error: ' + node.err));
		return;
	} else if ('g' in node) {
		line.appendChild(span('json-bool', 'true'));
		line.appendChild(span('json-type-hint', '(' + node.g + '.' + node.b + ')'));
		return;
	}
	const type = node.t;
	if (type === 'STRING') {
		appendString(line, node.s);
		line.appendChild(span('json-type-hint', '(string)'));
	} else if (type === 'BYTES') {
		line.appendChild(span('json-string', node.s + (node.x ? ' \u2026' : '')));
		line.appendChild(span('json-type-hint ui', '(' + node.n + ' bytes' + (node.x ? ', only the first 16 were logged' : '') + ')'));
	} else if (type === 'LONG') {
		line.appendChild(span('json-number', '"' + node.s + '"'));
		line.appendChild(span('json-type-hint', '(long)'));
		for (const [label, id] of jumpTargets(node.s)) {
			line.appendChild(link('json-jump ui', '\u21aa ' + label, function () {
				select(id, true);
			}, 'Jump to the ' + label));
		}
	} else {
		line.appendChild(span('json-number', node.s));
		line.appendChild(span('json-type-hint', '(' + String(type).toLowerCase() + ')'));
	}
}

function badge(line, node) {
	if (node.p) {
		line.appendChild(span('json-badge', node.p.replace(/[\[\]]/g, '').toLowerCase()));
	}
}

function buildChildren(container, node, depth, path) {
	const next = isWrapper(node) ? depth : depth + 1;
	if ('o' in node) {
		const type = el('div', 'json-line');
		type.appendChild(span('json-key', '"_"'));
		type.appendChild(span('json-punct', ': '));
		type.appendChild(ctorName(node));
		if (node.f.length) {
			type.appendChild(span('json-punct', ','));
		}
		container.appendChild(type);
		node.f.forEach(function (field, index) {
			container.appendChild(makeNode(field[1], field[0], next, index + 1 < node.f.length, path.concat([index])));
		});
	} else {
		node.v.forEach(function (item, index) {
			container.appendChild(makeNode(item, null, next, index + 1 < node.v.length, path.concat([index])));
		});
		if (node.n > node.v.length) {
			container.appendChild(el('div', 'json-line json-punct ui', '\u2026 ' + (node.n - node.v.length) + ' more were not logged'));
		}
	}
}

function makeNode(node, key, depth, comma, path) {
	const wrap = el('div', 'json-node');
	const line = el('div', 'json-line');
	wrap.appendChild(line);
	const object = ('o' in node);
	const vector = ('v' in node);
	if (key !== null) {
		line.appendChild(span('json-key', '"' + key + '"'));
		line.appendChild(span('json-punct', ': '));
	}
	badge(line, node);
	if (object && !node.f.length) {
		line.appendChild(span('json-punct', '{ '));
		line.appendChild(span('json-key', '"_"'));
		line.appendChild(span('json-punct', ': '));
		line.appendChild(ctorName(node));
		line.appendChild(span('json-punct', ' }' + (comma ? ',' : '')));
		addActions(line, node, false, path);
		return wrap;
	} else if (vector && !node.v.length) {
		line.appendChild(span('json-punct', '[]' + (comma ? ',' : '')));
		addActions(line, node, false, path);
		return wrap;
	} else if (!object && !vector) {
		appendScalar(line, node);
		if (comma) {
			line.appendChild(span('json-punct', ','));
		}
		addActions(line, node, true, path);
		return wrap;
	}
	const toggle = span('json-toggle', '\u25be');
	line.insertBefore(toggle, line.firstChild);
	line.appendChild(span('json-punct', object ? '{' : '['));
	const summary = span('json-summary', object
		? ' "_": "' + node.o + '", \u2026 }' + (comma ? ',' : '')
		: ' \u2026 ]' + (comma ? ',' : ''));
	line.appendChild(summary);
	if (vector) {
		line.appendChild(span('json-type-hint ui', '(' + node.n + (node.n === 1 ? ' item' : ' items') + ')'));
	}
	addActions(line, node, false, path);
	const children = el('div', 'json-children');
	const tail = el('div', 'json-line');
	tail.appendChild(span('json-punct', (object ? '}' : ']') + (comma ? ',' : '')));
	wrap.appendChild(children);
	wrap.appendChild(tail);
	let built = false;
	let opened = false;
	const setOpen = function (open) {
		opened = open;
		if (open && !built) {
			built = true;
			buildChildren(children, node, depth, path);
		}
		toggle.textContent = open ? '\u25be' : '\u25b8';
		children.style.display = open ? '' : 'none';
		tail.style.display = open ? '' : 'none';
		summary.style.display = open ? 'none' : '';
	};
	wrap.tlSetOpen = setOpen;
	wrap.tlChildren = children;
	toggle.addEventListener('click', function () {
		setOpen(!opened);
	});
	summary.addEventListener('click', function () {
		setOpen(true);
	});
	setOpen(depth < kExpandDepth && (!vector || node.v.length <= kVectorOpenLimit));
	return wrap;
}

function walk(wrap, callback) {
	if (!wrap.tlSetOpen) {
		return;
	}
	callback(wrap);
	for (const child of wrap.tlChildren.children) {
		walk(child, callback);
	}
}

function expandAll(root) {
	walk(root, function (wrap) {
		wrap.tlSetOpen(true);
	});
}

function collapseAll(root) {
	if (!root.tlSetOpen) {
		return;
	}
	root.tlSetOpen(true);
	for (const child of root.tlChildren.children) {
		walk(child, function (wrap) {
			wrap.tlSetOpen(false);
		});
	}
}

function actionButton(text, callback) {
	const button = el('button', 'ui', text);
	button.type = 'button';
	button.addEventListener('click', callback);
	return button;
}

function millis(time) {
	const parts = /^(\d+):(\d+):(\d+)\.(\d+)$/.exec(time || '');
	if (!parts) {
		return null;
	}
	return ((Number(parts[1]) * 60 + Number(parts[2])) * 60 + Number(parts[3])) * 1000 + Number(parts[4]);
}

function delta(from, till) {
	const a = millis(from);
	const b = millis(till);
	if (a === null || b === null) {
		return '';
	}
	let result = b - a;
	if (result < 0) {
		result += 24 * 3600 * 1000;
	}
	return result < 1000 ? (result + ' ms') : ((result / 1000).toFixed(result < 10000 ? 2 : 1) + ' s');
}

function linkedRows(entry) {
	const result = [];
	if (entry.k === 's' && entry.m) {
		entry.m.forEach(function (id, index) {
			const answer = state.answers.get(id);
			if (answer && answer.i !== entry.i) {
				result.push({
					target: answer.i,
					method: entry.mn ? entry.mn[index] : entry.n,
					result: answer.n,
					time: delta(entry.t, answer.t),
				});
			}
		});
	} else if (entry.k === 'r' && entry.r) {
		entry.r.forEach(function (id, index) {
			const request = state.sent.get(id);
			result.push({
				target: request ? request.i : 0,
				method: request ? request.n : 'request ' + id,
				result: entry.rn ? entry.rn[index] : entry.n,
				time: request ? delta(request.t, entry.t) : 'not in the log',
			});
		});
	}
	return result;
}

function renderTitle(entry) {
	const title = el('div', 'entry-title');
	title.appendChild(span('badge badge-' + entry.k + ' ui', kindName(entry.k)));
	const name = el('div', 'entry-name');
	const split = entry.n.indexOf(': ');
	const prefix = (split > 0) ? entry.n.slice(0, split) : '';
	if (prefix === 'msg_container' || prefix === 'rpc_result') {
		name.appendChild(span('entry-prefix', prefix));
		name.appendChild(span('', entry.n.slice(split + 2)));
	} else {
		name.appendChild(span('', entry.n));
	}
	name.title = entry.n;
	title.appendChild(name);
	const meta = el('div', 'entry-meta');
	meta.appendChild(span('', entry.t));
	meta.appendChild(span('', 'dc ' + entry.d));
	if (entry.s) {
		meta.appendChild(span('', formatSize(entry.s)));
	}
	title.appendChild(meta);
	return title;
}

function renderFacts(entry) {
	const facts = [];
	if (entry.m && entry.m.length) {
		facts.push(['msg_id', entry.m[0]]);
	}
	if (entry.r && entry.r.length === 1) {
		facts.push(['req_msg_id', entry.r[0]]);
	}
	if (entry.session) {
		facts.push(['session', entry.session]);
	}
	if (entry.key) {
		facts.push(['auth key', entry.key]);
	}
	if (entry.pdc) {
		facts.push(['connection', 'dc ' + entry.pdc]);
	}
	facts.push(['file', entry.f + (entry.ln ? ':' + entry.ln : '')]);
	facts.push(['log stamp', entry.q]);
	const grid = el('div', 'facts');
	for (const [key, value] of facts) {
		grid.appendChild(span('fact-key ui', key));
		const cell = span('fact-value', value);
		cell.title = 'Click to copy';
		cell.addEventListener('click', function () {
			copy(value);
		});
		grid.appendChild(cell);
	}
	return grid;
}

function renderLinks(entry) {
	const rows = linkedRows(entry);
	if (!rows.length) {
		return null;
	}
	const wrap = el('div', 'links');
	const noun = (entry.k === 's')
		? (rows.length === 1 ? 'response' : 'responses')
		: (rows.length === 1 ? 'request' : 'requests');
	const list = el('div', 'links-list');
	for (const row of rows) {
		const line = el('div', 'links-row' + (row.target ? '' : ' missing'));
		line.appendChild(span('links-arrow', entry.k === 's' ? '\u21aa' : '\u21a9'));
		const text = span('links-text');
		text.appendChild(span('links-method', row.method));
		text.appendChild(span('links-sep', ' \u2192 '));
		text.appendChild(span('links-result', row.result));
		text.title = row.method + ' \u2192 ' + row.result;
		line.appendChild(text);
		line.appendChild(span('links-time ui', row.time));
		if (row.target) {
			line.addEventListener('click', function () {
				select(row.target, true);
			});
		}
		list.appendChild(line);
	}
	const head = el('div', 'links-head ui');
	if (rows.length > 3) {
		const toggle = span('links-toggle');
		head.appendChild(toggle);
		head.appendChild(document.createTextNode(rows.length + ' ' + noun));
		head.classList.add('foldable');
		const setOpen = function (open) {
			toggle.textContent = open ? '\u25be' : '\u25b8';
			list.style.display = open ? '' : 'none';
		};
		let opened = false;
		head.addEventListener('click', function () {
			opened = !opened;
			setOpen(opened);
		});
		setOpen(false);
	} else {
		head.textContent = noun;
	}
	wrap.appendChild(head);
	wrap.appendChild(list);
	return wrap;
}

function renderDetail(entry) {
	state.detail = entry;
	const box = els.detail;
	box.textContent = '';

	const header = el('div', 'entry-header');
	header.appendChild(renderTitle(entry));
	header.appendChild(renderFacts(entry));
	const links = renderLinks(entry);
	if (links) {
		header.appendChild(links);
	}
	box.appendChild(header);

	const actions = el('div', 'detail-actions');
	actions.appendChild(actionButton('Copy entry', function () {
		copy(entry.raw);
	}));
	box.appendChild(actions);

	if (!entry.tree) {
		box.appendChild(el('pre', 'raw', entry.raw));
		return;
	}
	const tree = el('div', 'json-tree');
	const root = makeNode(entry.tree, null, 0, false, []);
	if (entry.pp) {
		actions.appendChild(actionButton('Open on schema.jppgr.am', function () {
			openOnSchema(entry.pp, true);
		}));
	}
	actions.appendChild(actionButton('Copy JSON', function () {
		copy(JSON.stringify(jsonOf(entry.tree), null, 2));
	}));
	actions.appendChild(actionButton('Expand all', function () {
		expandAll(root);
	}));
	actions.appendChild(actionButton('Collapse all', function () {
		collapseAll(root);
	}));
	if (entry.partial) {
		box.appendChild(el('div', 'note ui', 'The app could not decode this message past the error, the rest was not logged.'));
	}
	tree.appendChild(root);
	box.appendChild(tree);
}

function onKey(e) {
	if (confirmShown()) {
		if (e.key === 'Escape') {
			hideConfirm();
			e.preventDefault();
		}
		return;
	}
	const inFilter = (document.activeElement === els.filter);
	const command = e.ctrlKey || e.metaKey;
	if (e.key === 'ArrowDown') {
		move(1);
	} else if (e.key === 'ArrowUp') {
		move(-1);
	} else if (e.key === 'PageDown' && !inFilter) {
		move(Math.max(1, Math.floor(els.list.clientHeight / rowHeight()) - 1));
	} else if (e.key === 'PageUp' && !inFilter) {
		move(-Math.max(1, Math.floor(els.list.clientHeight / rowHeight()) - 1));
	} else if (e.key === 'Home' && !inFilter && state.view.length) {
		select(state.view[0].i, true);
	} else if (e.key === 'End' && !inFilter && state.view.length) {
		select(state.view[state.view.length - 1].i, true);
	} else if (e.key === 'Escape') {
		if (els.filter.value) {
			els.filter.value = '';
			runQuery();
		} else {
			post({ event: 'close' });
		}
	} else if (command && (e.key === 'f' || e.key === 'F')) {
		els.filter.focus();
		els.filter.select();
	} else if (e.key === 'F5' || (command && (e.key === 'r' || e.key === 'R'))) {
		refresh();
	} else if (e.key === '/' && !inFilter) {
		els.filter.focus();
	} else if (command && (e.key === 'w' || e.key === 'W')) {
		post({ event: 'close' });
	} else {
		return;
	}
	e.preventDefault();
}

function refresh() {
	post({ event: 'refresh' });
}

function bindSplit() {
	els.split.addEventListener('pointerdown', function (e) {
		e.preventDefault();
		els.split.setPointerCapture(e.pointerId);
		const moveSplit = function (event) {
			const rect = els.main.getBoundingClientRect();
			const x = Math.min(Math.max(event.clientX - rect.left, 240), rect.width - 240);
			els.list.style.flexBasis = x + 'px';
			renderRows(true);
		};
		const stop = function () {
			els.split.removeEventListener('pointermove', moveSplit);
			els.split.removeEventListener('pointerup', stop);
			els.split.removeEventListener('pointercancel', stop);
		};
		els.split.addEventListener('pointermove', moveSplit);
		els.split.addEventListener('pointerup', stop);
		els.split.addEventListener('pointercancel', stop);
	});
}

function init() {
	for (const id of ['filter', 'kinds', 'dcs', 'refresh', 'folder', 'clear', 'status', 'main', 'list', 'spacer', 'rows', 'empty', 'split', 'detail', 'placeholder', 'confirm']) {
		els[id] = document.getElementById(id);
	}
	els.confirmText = document.getElementById('confirm-text');
	els.confirmOk = document.getElementById('confirm-ok');
	els.confirmCancel = document.getElementById('confirm-cancel');
	els.flash = el('div', 'flash ui');
	document.body.appendChild(els.flash);
	applyTheme();
	renderChips();
	renderStatus();
	els.filter.addEventListener('input', function () {
		clearTimeout(state.queryTimer);
		state.queryTimer = setTimeout(runQuery, 150);
	});
	els.refresh.addEventListener('click', refresh);
	els.clear.addEventListener('click', askClear);
	els.confirmCancel.addEventListener('click', hideConfirm);
	els.confirmOk.addEventListener('click', function () {
		hideConfirm();
		post({ event: 'clear' });
	});
	els.confirm.addEventListener('click', function (e) {
		if (e.target === els.confirm) {
			hideConfirm();
		}
	});
	els.folder.addEventListener('click', function () {
		post({ event: 'folder' });
	});
	els.list.addEventListener('scroll', function () {
		renderRows(false);
	});
	els.rows.addEventListener('click', function (e) {
		const row = e.target.closest('.row');
		if (row) {
			select(Number(row.dataset.id), false);
		}
	});
	window.addEventListener('resize', function () {
		renderRows(true);
	});
	document.addEventListener('keydown', onKey);
	document.addEventListener('click', function (e) {
		const anchor = e.target.closest('a');
		if (anchor) {
			e.preventDefault();
		}
	});
	bindSplit();
	els.filter.value = document.documentElement.dataset.query || '';
	state.query = els.filter.value.trim();
	loadList();
	els.filter.focus();
	els.filter.select();
}

function setQuery(query) {
	els.filter.value = query;
	clearTimeout(state.queryTimer);
	resetDetail();
	els.list.scrollTop = 0;
	runQuery();
	els.filter.focus();
	els.filter.select();
}

window.MtpInspector = {
	updated: function () {
		if (els.list) {
			loadList();
		}
	},
	cleared: function () {
		if (els.list) {
			resetDetail();
			els.list.scrollTop = 0;
			renderRows(true);
		}
	},
	setQuery: function (data) {
		if (els.list) {
			setQuery(data.query);
		}
	},
	flash: function (data) {
		if (els.list) {
			flash(data.text, 5000);
		}
	},
	updateStyles: function (styles) {
		document.documentElement.setAttribute('style', styles);
		applyTheme();
	},
};

document.addEventListener('DOMContentLoaded', init);
})();
